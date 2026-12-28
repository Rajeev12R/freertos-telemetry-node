#define _POSIX_C_SOURCE 200809L
#include "telemetry_node.h"
#include "freertos_compat.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

typedef struct {
    TelemetryStats   *stats;
    QueueHandle_t     queue;
    SemaphoreHandle_t cal_mutex; /* Priority-inheritance mutex for calibration data */
    int32_t           temp_offset_x100;
} NodeContext;

static NodeContext s_node;

/* Encode MQTT 3.1.1 CONNECT packet */
size_t mqtt_build_connect_packet(uint8_t *buf, size_t cap, const char *client_id) {
    size_t cid_len = strlen(client_id);
    size_t rem_len = 10 + 2 + cid_len;
    if (cap < 2 + rem_len) return 0;

    size_t idx = 0;
    buf[idx++] = 0x10; /* CONNECT */
    buf[idx++] = (uint8_t)rem_len;
    buf[idx++] = 0x00; buf[idx++] = 0x04; /* Protocol Name "MQTT" */
    buf[idx++] = 'M';  buf[idx++] = 'Q'; buf[idx++] = 'T'; buf[idx++] = 'T';
    buf[idx++] = 0x04; /* Protocol Level 4 (3.1.1) */
    buf[idx++] = 0x02; /* Clean Session */
    buf[idx++] = 0x00; buf[idx++] = 0x3C; /* Keep Alive = 60s */
    buf[idx++] = (uint8_t)(cid_len >> 8);
    buf[idx++] = (uint8_t)(cid_len & 0xFF);
    memcpy(buf + idx, client_id, cid_len);
    idx += cid_len;
    return idx;
}

/* Encode MQTT 3.1.1 PUBLISH (QoS 0) packet */
size_t mqtt_build_publish_packet(uint8_t *buf, size_t cap,
                                 const char *topic, const char *payload) {
    size_t tlen = strlen(topic);
    size_t plen = strlen(payload);
    size_t rem_len = 2 + tlen + plen;
    if (rem_len >= 128 || cap < 2 + rem_len) return 0;

    size_t idx = 0;
    buf[idx++] = 0x30; /* PUBLISH QoS 0 */
    buf[idx++] = (uint8_t)rem_len;
    buf[idx++] = (uint8_t)(tlen >> 8);
    buf[idx++] = (uint8_t)(tlen & 0xFF);
    memcpy(buf + idx, topic, tlen);
    idx += tlen;
    memcpy(buf + idx, payload, plen);
    idx += plen;
    return idx;
}

/* Non-blocking lwIP/POSIX TCP socket send helper */
static int mqtt_lwip_connect(uint16_t port) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);

    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        close(fd);
        return -1;
    }

    int flags = fcntl(fd, F_GETFL, 0);
    if (flags >= 0) {
        fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    }

    uint8_t pkt[64];
    size_t n = mqtt_build_connect_packet(pkt, sizeof(pkt), "esp32-telemetry-node");
    if (n > 0) {
        send(fd, pkt, n, 0);
    }
    return fd;
}

static void sensor_read_task(void *arg) {
    NodeContext *ctx = (NodeContext *)arg;
    TickType_t last_wake = xTaskGetTickCount();
    uint32_t seq = 1;
    uint32_t period = ctx->stats->period_ms > 0 ? ctx->stats->period_ms : TELEMETRY_PERIOD_MS;

    while (ctx->stats->running) {
        int32_t offset = 0;
        if (xSemaphoreTake(ctx->cal_mutex, pdMS_TO_TICKS(50)) == pdTRUE) {
            offset = ctx->temp_offset_x100;
            xSemaphoreGive(ctx->cal_mutex);
        }

        uint32_t cur_seq = seq++;
        TelemetrySample s = {
            .seq_id = cur_seq,
            .sample_ts_us = rt_time_us(),
            .temp_c_x100 = 2450 + offset + (int32_t)(cur_seq % 25U),
            .humidity_x100 = 5200 + (int32_t)(cur_seq % 40U),
            .rssi_dbm = -54
        };

        if (xQueueSend(ctx->queue, &s, pdMS_TO_TICKS(QUEUE_TIMEOUT_MS)) == pdTRUE) {
            ctx->stats->samples_produced++;
        } else {
            ctx->stats->queue_timeouts++;
        }

        ctx->stats->sensor_heartbeat++;
        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(period));
    }
}

static void mqtt_publish_task(void *arg) {
    NodeContext *ctx = (NodeContext *)arg;
    int sock = (ctx->stats->broker_port > 0) ? mqtt_lwip_connect(ctx->stats->broker_port) : -1;

    while (ctx->stats->running) {
        TelemetrySample s;
        if (xQueueReceive(ctx->queue, &s, pdMS_TO_TICKS(QUEUE_TIMEOUT_MS)) == pdTRUE) {
            char payload[96];
            snprintf(payload, sizeof(payload),
                     "{\"seq\":%u,\"temp\":%d.%02d,\"hum\":%d.%02d,\"rssi\":%d}",
                     (unsigned)s.seq_id,
                     (int)(s.temp_c_x100 / 100), (int)(s.temp_c_x100 % 100),
                     (int)(s.humidity_x100 / 100), (int)(s.humidity_x100 % 100),
                     (int)s.rssi_dbm);

            uint8_t pkt[160];
            size_t plen = mqtt_build_publish_packet(pkt, sizeof(pkt), "esp32/telemetry", payload);
            if (sock >= 0 && plen > 0) {
                ssize_t sent = send(sock, pkt, plen, 0);
                if (sent < 0 && errno != EAGAIN && errno != EWOULDBLOCK) {
                    close(sock);
                    sock = mqtt_lwip_connect(ctx->stats->broker_port);
                }
            }

            uint64_t lat = rt_time_us() - s.sample_ts_us;
            ctx->stats->last_e2e_latency_us = lat;
            if (lat > ctx->stats->max_e2e_latency_us) {
                ctx->stats->max_e2e_latency_us = lat;
            }
            ctx->stats->mqtt_published++;
        }
        ctx->stats->mqtt_heartbeat++;
    }

    if (sock >= 0) close(sock);
}

static void watchdog_task(void *arg) {
    NodeContext *ctx = (NodeContext *)arg;
    uint32_t prev_sensor = 0;
    uint32_t prev_mqtt = 0;
    uint64_t last_progress_us = rt_time_us();

    while (ctx->stats->running) {
        vTaskDelay(pdMS_TO_TICKS(250));
        uint32_t cur_sensor = ctx->stats->sensor_heartbeat;
        uint32_t cur_mqtt = ctx->stats->mqtt_heartbeat;

        if (cur_sensor != prev_sensor && cur_mqtt != prev_mqtt) {
            prev_sensor = cur_sensor;
            prev_mqtt = cur_mqtt;
            last_progress_us = rt_time_us();
        } else if ((rt_time_us() - last_progress_us) > (uint64_t)WATCHDOG_DEADLINE_MS * 1000ULL) {
            ctx->stats->watchdog_resets++;
            last_progress_us = rt_time_us();
        }
    }
}

void telemetry_node_start(TelemetryStats *stats) {
    memset(&s_node, 0, sizeof(s_node));
    s_node.stats = stats;
    s_node.stats->running = true;
    s_node.queue = xQueueCreate(TELEMETRY_QUEUE_LEN, sizeof(TelemetrySample));
    s_node.cal_mutex = xSemaphoreCreateMutex();
    s_node.temp_offset_x100 = 15;

    xTaskCreate(sensor_read_task, "sensor_read", 4096, &s_node, TASK_PRIO_SENSOR, NULL);
    xTaskCreate(mqtt_publish_task, "mqtt_pub",   4096, &s_node, TASK_PRIO_MQTT, NULL);
    xTaskCreate(watchdog_task,    "watchdog",   2048, &s_node, TASK_PRIO_WATCHDOG, NULL);
}

void telemetry_node_stop(TelemetryStats *stats) {
    if (stats) {
        stats->running = false;
    }
    vTaskDelay(pdMS_TO_TICKS(300));
    if (s_node.queue) {
        vQueueDelete(s_node.queue);
        s_node.queue = NULL;
    }
    if (s_node.cal_mutex) {
        vSemaphoreDelete(s_node.cal_mutex);
        s_node.cal_mutex = NULL;
    }
}
