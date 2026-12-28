#ifndef TELEMETRY_NODE_H
#define TELEMETRY_NODE_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define TELEMETRY_QUEUE_LEN     16
#define TELEMETRY_PERIOD_MS     1000
#define QUEUE_TIMEOUT_MS        200
#define WATCHDOG_DEADLINE_MS    2500

#define TASK_PRIO_SENSOR        4
#define TASK_PRIO_MQTT          5
#define TASK_PRIO_WATCHDOG      6

typedef struct {
    uint32_t seq_id;
    uint64_t sample_ts_us;
    int32_t  temp_c_x100;
    int32_t  humidity_x100;
    int8_t   rssi_dbm;
} TelemetrySample;

typedef struct {
    uint32_t samples_produced;
    uint32_t mqtt_published;
    uint32_t queue_timeouts;
    uint32_t watchdog_resets;
    uint64_t max_e2e_latency_us;
    uint64_t last_e2e_latency_us;
    volatile uint32_t sensor_heartbeat;
    volatile uint32_t mqtt_heartbeat;
    volatile bool     running;
    uint16_t          broker_port;
    uint32_t          period_ms;
} TelemetryStats;

void telemetry_node_start(TelemetryStats *stats);
void telemetry_node_stop(TelemetryStats *stats);

/* MQTT 3.1.1 packet helpers (used by both lwIP non-blocking client and tests) */
size_t mqtt_build_connect_packet(uint8_t *buf, size_t cap, const char *client_id);
size_t mqtt_build_publish_packet(uint8_t *buf, size_t cap,
                                 const char *topic, const char *payload);

#ifdef __cplusplus
}
#endif

#endif /* TELEMETRY_NODE_H */
