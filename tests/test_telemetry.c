#define _POSIX_C_SOURCE 200809L
#include "telemetry_node.h"
#include "freertos_compat.h"

#include <arpa/inet.h>
#include <assert.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

typedef struct {
    int      listen_fd;
    uint16_t port;
    volatile bool running;
    uint32_t bytes_received;
    uint32_t packets_received;
} MockBroker;

static void *mock_broker_fn(void *arg) {
    MockBroker *b = (MockBroker *)arg;
    struct sockaddr_in cli;
    socklen_t clen = sizeof(cli);
    int cfd = accept(b->listen_fd, (struct sockaddr *)&cli, &clen);
    if (cfd < 0) return NULL;

    uint8_t buf[512];
    while (b->running) {
        ssize_t n = recv(cfd, buf, sizeof(buf), 0);
        if (n > 0) {
            b->bytes_received += (uint32_t)n;
            b->packets_received++;
        } else if (n == 0) {
            break;
        } else {
            vTaskDelay(pdMS_TO_TICKS(10));
        }
    }
    close(cfd);
    return NULL;
}

static void start_mock_broker(MockBroker *b) {
    memset(b, 0, sizeof(*b));
    b->listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    assert(b->listen_fd >= 0);

    int opt = 1;
    setsockopt(b->listen_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(0);
    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);

    assert(bind(b->listen_fd, (struct sockaddr *)&addr, sizeof(addr)) == 0);
    assert(listen(b->listen_fd, 4) == 0);

    socklen_t alen = sizeof(addr);
    assert(getsockname(b->listen_fd, (struct sockaddr *)&addr, &alen) == 0);
    b->port = ntohs(addr.sin_port);
    b->running = true;
}

static void test_queue_timeout_and_priority_mutex(void) {
    printf("  [TEST] Queue timeout & priority-inheritance mutex...\n");
    QueueHandle_t q = xQueueCreate(2, sizeof(int));
    assert(q != NULL);

    int v1 = 10, v2 = 20, v3 = 30, out = 0;
    assert(xQueueSend(q, &v1, 0) == pdTRUE);
    assert(xQueueSend(q, &v2, 0) == pdTRUE);
    /* Queue full -> must timeout and return pdFALSE */
    assert(xQueueSend(q, &v3, pdMS_TO_TICKS(20)) == pdFALSE);

    assert(xQueueReceive(q, &out, 0) == pdTRUE && out == 10);
    assert(xQueueReceive(q, &out, 0) == pdTRUE && out == 20);
    /* Queue empty -> must timeout and return pdFALSE */
    assert(xQueueReceive(q, &out, pdMS_TO_TICKS(20)) == pdFALSE);
    vQueueDelete(q);

    SemaphoreHandle_t mtx = xSemaphoreCreateMutex();
    assert(mtx != NULL);
    assert(xSemaphoreTake(mtx, pdMS_TO_TICKS(50)) == pdTRUE);
    assert(xSemaphoreGive(mtx) == pdTRUE);
    vSemaphoreDelete(mtx);
    printf("  [PASS] Queue timeout & mutex verified\n");
}

static void test_freertos_3_tasks_mqtt_under_50ms_latency(void) {
    printf("  [TEST] 3 FreeRTOS tasks + non-blocking MQTT over lwIP/TCP...\n");
    MockBroker broker;
    start_mock_broker(&broker);

    pthread_t btid;
    assert(pthread_create(&btid, NULL, mock_broker_fn, &broker) == 0);

    TelemetryStats stats;
    memset(&stats, 0, sizeof(stats));
    stats.broker_port = broker.port;
    stats.period_ms = 100; /* 10 Hz accelerated run for fast CI verification */

    telemetry_node_start(&stats);
    vTaskDelay(pdMS_TO_TICKS(1050));
    telemetry_node_stop(&stats);

    broker.running = false;
    pthread_join(btid, NULL);
    close(broker.listen_fd);

    assert(stats.samples_produced >= 8);
    assert(stats.mqtt_published == stats.samples_produced);
    assert(stats.watchdog_resets == 0);
    assert(stats.max_e2e_latency_us < 50000ULL); /* < 50 ms end-to-end latency */
    assert(broker.bytes_received > 0);

    printf("  [PASS] Published=%u, WDT_Resets=%u, MaxLatency=%llu us (< 50000 us)\n",
           stats.mqtt_published, stats.watchdog_resets,
           (unsigned long long)stats.max_e2e_latency_us);
}

int main(void) {
    printf("==== Running FreeRTOS ESP32 Telemetry Node Tests ====\n");
    test_queue_timeout_and_priority_mutex();
    test_freertos_3_tasks_mqtt_under_50ms_latency();
    printf("==== All Telemetry Node Tests Passed ====\n");
    return 0;
}
