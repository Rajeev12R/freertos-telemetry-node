#ifndef FREERTOS_COMPAT_H
#define FREERTOS_COMPAT_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef ESP_PLATFORM

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "esp_timer.h"

static inline uint64_t rt_time_us(void) {
    return (uint64_t)esp_timer_get_time();
}

#else

/* Host-side POSIX FreeRTOS simulation primitives */
typedef uint32_t TickType_t;
typedef int      BaseType_t;
typedef unsigned UBaseType_t;
typedef void    *TaskHandle_t;
typedef void    *QueueHandle_t;
typedef void    *SemaphoreHandle_t;
typedef void (*TaskFunction_t)(void *);

#define pdTRUE          1
#define pdFALSE         0
#define pdPASS          1
#define portMAX_DELAY   0xFFFFFFFFU
#define pdMS_TO_TICKS(ms) ((TickType_t)(ms))

BaseType_t        xTaskCreate(TaskFunction_t fn, const char *name,
                              uint32_t stack_words, void *arg,
                              UBaseType_t prio, TaskHandle_t *handle);
void              vTaskDelete(TaskHandle_t handle);
void              vTaskDelay(TickType_t ticks);
TickType_t        xTaskGetTickCount(void);
void              vTaskDelayUntil(TickType_t *prev_wake, TickType_t inc);

QueueHandle_t     xQueueCreate(UBaseType_t len, UBaseType_t item_size);
BaseType_t        xQueueSend(QueueHandle_t q, const void *item, TickType_t wait_ticks);
BaseType_t        xQueueReceive(QueueHandle_t q, void *out, TickType_t wait_ticks);
void              vQueueDelete(QueueHandle_t q);

SemaphoreHandle_t xSemaphoreCreateMutex(void);
BaseType_t        xSemaphoreTake(SemaphoreHandle_t mtx, TickType_t wait_ticks);
BaseType_t        xSemaphoreGive(SemaphoreHandle_t mtx);
void              vSemaphoreDelete(SemaphoreHandle_t mtx);

uint64_t          rt_time_us(void);

#endif /* ESP_PLATFORM */

#endif /* FREERTOS_COMPAT_H */
