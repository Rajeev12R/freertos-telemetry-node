#include "telemetry_node.h"
#include "freertos_compat.h"
#include <stdio.h>
#include <string.h>

#ifdef ESP_PLATFORM
void app_main(void) {
    static TelemetryStats stats;
    memset(&stats, 0, sizeof(stats));
    stats.period_ms = TELEMETRY_PERIOD_MS;
    telemetry_node_start(&stats);
}
#elif !defined(UNIT_TEST)
int main(void) {
    TelemetryStats stats;
    memset(&stats, 0, sizeof(stats));
    stats.period_ms = 200; /* Fast 5 Hz demo on host */

    printf("FreeRTOS ESP32 Telemetry Node (Host Simulation)\n");
    telemetry_node_start(&stats);
    vTaskDelay(pdMS_TO_TICKS(1200));
    telemetry_node_stop(&stats);

    printf("Produced=%u Published=%u Timeouts=%u WDT_Resets=%u MaxLatency=%llu us\n",
           stats.samples_produced, stats.mqtt_published, stats.queue_timeouts,
           stats.watchdog_resets, (unsigned long long)stats.max_e2e_latency_us);
    return 0;
}
#endif
