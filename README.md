# FreeRTOS Telemetry Node on ESP32

A preemptive FreeRTOS telemetry node for ESP32 featuring priority-based task scheduling, queue-based IPC, priority-inheritance mutexes, deadline-monitored watchdog supervision, and a non-blocking MQTT 3.1.1 client over lwIP/TCP.

## Tasks & Priorities
1. `sensor_read` (`TASK_PRIO_SENSOR = 4`): Samples temperature/humidity/RSSI at 1 Hz (`vTaskDelayUntil`) under a priority-inheritance mutex (`xSemaphoreCreateMutex`) and pushes `TelemetrySample` items to a FreeRTOS queue (`xQueueSend` with timeout).
2. `mqtt_pub` (`TASK_PRIO_MQTT = 5`): Receives samples via `xQueueReceive`, encodes MQTT 3.1.1 `PUBLISH` frames, transmits non-blockingly over lwIP/TCP, and tracks end-to-end publish latency (< 50 ms).
3. `watchdog` (`TASK_PRIO_WATCHDOG = 6`): Monitors task heartbeats against `WATCHDOG_DEADLINE_MS` to detect stalls or priority inversion.

## Build & Test (Host POSIX Simulation)
```sh
make all
make test
```

## Build for ESP32 (ESP-IDF / PlatformIO)
```sh
idf.py set-target esp32 && idf.py build
# or
pio run -e esp32dev
```
