#ifndef ESP_PLATFORM

#define _POSIX_C_SOURCE 200809L
#include "freertos_compat.h"

#include <errno.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

typedef struct {
    TaskFunction_t fn;
    void          *arg;
    pthread_t      tid;
} SimTask;

typedef struct {
    uint8_t        *buf;
    UBaseType_t     cap;
    UBaseType_t     item_size;
    UBaseType_t     head;
    UBaseType_t     tail;
    UBaseType_t     count;
    pthread_mutex_t lock;
    pthread_cond_t  not_empty;
    pthread_cond_t  not_full;
} SimQueue;

typedef struct {
    pthread_mutex_t lock;
} SimMutex;

static void *task_trampoline(void *p) {
    SimTask *t = (SimTask *)p;
    t->fn(t->arg);
    free(t);
    return NULL;
}

uint64_t rt_time_us(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000ULL + (uint64_t)ts.tv_nsec / 1000ULL;
}

TickType_t xTaskGetTickCount(void) {
    return (TickType_t)(rt_time_us() / 1000ULL);
}

BaseType_t xTaskCreate(TaskFunction_t fn, const char *name,
                       uint32_t stack_words, void *arg,
                       UBaseType_t prio, TaskHandle_t *handle) {
    (void)name;
    (void)stack_words;
    (void)prio;
    SimTask *t = (SimTask *)calloc(1, sizeof(SimTask));
    if (!t) return pdFALSE;
    t->fn = fn;
    t->arg = arg;
    if (pthread_create(&t->tid, NULL, task_trampoline, t) != 0) {
        free(t);
        return pdFALSE;
    }
    if (handle) {
        *handle = t;
    } else {
        pthread_detach(t->tid);
    }
    return pdPASS;
}

void vTaskDelete(TaskHandle_t handle) {
    if (handle) {
        SimTask *t = (SimTask *)handle;
        pthread_join(t->tid, NULL);
    }
}

void vTaskDelay(TickType_t ticks) {
    struct timespec ts = {
        .tv_sec = (time_t)(ticks / 1000U),
        .tv_nsec = (long)((ticks % 1000U) * 1000000L)
    };
    nanosleep(&ts, NULL);
}

void vTaskDelayUntil(TickType_t *prev_wake, TickType_t inc) {
    TickType_t now = xTaskGetTickCount();
    TickType_t target = *prev_wake + inc;
    if ((int32_t)(target - now) > 0) {
        vTaskDelay(target - now);
    }
    *prev_wake = target;
}

static void add_ms_to_timespec(struct timespec *ts, TickType_t ms) {
    clock_gettime(CLOCK_REALTIME, ts);
    ts->tv_sec += (time_t)(ms / 1000U);
    ts->tv_nsec += (long)((ms % 1000U) * 1000000L);
    if (ts->tv_nsec >= 1000000000L) {
        ts->tv_sec++;
        ts->tv_nsec -= 1000000000L;
    }
}

QueueHandle_t xQueueCreate(UBaseType_t len, UBaseType_t item_size) {
    SimQueue *q = (SimQueue *)calloc(1, sizeof(SimQueue));
    if (!q) return NULL;
    q->buf = (uint8_t *)calloc(len, item_size);
    if (!q->buf) {
        free(q);
        return NULL;
    }
    q->cap = len;
    q->item_size = item_size;
    pthread_mutex_init(&q->lock, NULL);
    pthread_cond_init(&q->not_empty, NULL);
    pthread_cond_init(&q->not_full, NULL);
    return q;
}

BaseType_t xQueueSend(QueueHandle_t qh, const void *item, TickType_t wait_ticks) {
    SimQueue *q = (SimQueue *)qh;
    pthread_mutex_lock(&q->lock);

    if (wait_ticks == 0 && q->count == q->cap) {
        pthread_mutex_unlock(&q->lock);
        return pdFALSE;
    }

    if (wait_ticks != portMAX_DELAY) {
        struct timespec deadline;
        add_ms_to_timespec(&deadline, wait_ticks);
        while (q->count == q->cap) {
            if (pthread_cond_timedwait(&q->not_full, &q->lock, &deadline) == ETIMEDOUT) {
                if (q->count == q->cap) {
                    pthread_mutex_unlock(&q->lock);
                    return pdFALSE;
                }
                break;
            }
        }
    } else {
        while (q->count == q->cap) {
            pthread_cond_wait(&q->not_full, &q->lock);
        }
    }

    memcpy(q->buf + (q->head * q->item_size), item, q->item_size);
    q->head = (q->head + 1U) % q->cap;
    q->count++;
    pthread_cond_signal(&q->not_empty);
    pthread_mutex_unlock(&q->lock);
    return pdTRUE;
}

BaseType_t xQueueReceive(QueueHandle_t qh, void *out, TickType_t wait_ticks) {
    SimQueue *q = (SimQueue *)qh;
    pthread_mutex_lock(&q->lock);

    if (wait_ticks == 0 && q->count == 0) {
        pthread_mutex_unlock(&q->lock);
        return pdFALSE;
    }

    if (wait_ticks != portMAX_DELAY) {
        struct timespec deadline;
        add_ms_to_timespec(&deadline, wait_ticks);
        while (q->count == 0) {
            if (pthread_cond_timedwait(&q->not_empty, &q->lock, &deadline) == ETIMEDOUT) {
                if (q->count == 0) {
                    pthread_mutex_unlock(&q->lock);
                    return pdFALSE;
                }
                break;
            }
        }
    } else {
        while (q->count == 0) {
            pthread_cond_wait(&q->not_empty, &q->lock);
        }
    }

    memcpy(out, q->buf + (q->tail * q->item_size), q->item_size);
    q->tail = (q->tail + 1U) % q->cap;
    q->count--;
    pthread_cond_signal(&q->not_full);
    pthread_mutex_unlock(&q->lock);
    return pdTRUE;
}

void vQueueDelete(QueueHandle_t qh) {
    SimQueue *q = (SimQueue *)qh;
    if (!q) return;
    pthread_cond_destroy(&q->not_empty);
    pthread_cond_destroy(&q->not_full);
    pthread_mutex_destroy(&q->lock);
    free(q->buf);
    free(q);
}

SemaphoreHandle_t xSemaphoreCreateMutex(void) {
    SimMutex *m = (SimMutex *)calloc(1, sizeof(SimMutex));
    if (!m) return NULL;
    pthread_mutexattr_t attr;
    pthread_mutexattr_init(&attr);
    pthread_mutexattr_setprotocol(&attr, PTHREAD_PRIO_INHERIT);
    pthread_mutex_init(&m->lock, &attr);
    pthread_mutexattr_destroy(&attr);
    return m;
}

BaseType_t xSemaphoreTake(SemaphoreHandle_t mh, TickType_t wait_ticks) {
    (void)wait_ticks;
    SimMutex *m = (SimMutex *)mh;
    return (pthread_mutex_lock(&m->lock) == 0) ? pdTRUE : pdFALSE;
}

BaseType_t xSemaphoreGive(SemaphoreHandle_t mh) {
    SimMutex *m = (SimMutex *)mh;
    return (pthread_mutex_unlock(&m->lock) == 0) ? pdTRUE : pdFALSE;
}

void vSemaphoreDelete(SemaphoreHandle_t mh) {
    SimMutex *m = (SimMutex *)mh;
    if (!m) return;
    pthread_mutex_destroy(&m->lock);
    free(m);
}

#endif /* !ESP_PLATFORM */
