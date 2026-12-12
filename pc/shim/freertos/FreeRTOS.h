#pragma once
// PC version: the FreeRTOS calls the firmware uses, on Windows threads.
// One tick is one millisecond, as on the board (CONFIG_FREERTOS_HZ=1000).
#include <cstdint>

typedef uint32_t TickType_t;
typedef int BaseType_t;
typedef unsigned UBaseType_t;
typedef void (*TaskFunction_t)(void *);
typedef struct PcTask *TaskHandle_t;
typedef struct PcSemaphore *SemaphoreHandle_t;
typedef struct PcSemaphore *QueueHandle_t;

#define pdTRUE 1
#define pdFALSE 0
#define pdPASS 1
#define pdFAIL 0
#define portMAX_DELAY 0xFFFFFFFFu
#define portTICK_PERIOD_MS 1
#define portTICK_RATE_MS 1
#define pdMS_TO_TICKS(ms) ((TickType_t)(ms))
#define configMAX_PRIORITIES 25
#define tskIDLE_PRIORITY 0
#define tskNO_AFFINITY 0x7FFFFFFF

BaseType_t xTaskCreatePinnedToCore(TaskFunction_t fn, const char *name, uint32_t stack, void *arg, UBaseType_t prio,
                                   TaskHandle_t *handle, BaseType_t core);
inline BaseType_t xTaskCreate(TaskFunction_t fn, const char *name, uint32_t stack, void *arg, UBaseType_t prio,
                              TaskHandle_t *handle) {
  return xTaskCreatePinnedToCore(fn, name, stack, arg, prio, handle, tskNO_AFFINITY);
}
void vTaskDelete(TaskHandle_t t);  // nullptr: ends the calling task
void vTaskDelay(TickType_t ticks);
TickType_t xTaskGetTickCount();

SemaphoreHandle_t xSemaphoreCreateMutex();
SemaphoreHandle_t xSemaphoreCreateBinary();
SemaphoreHandle_t xSemaphoreCreateRecursiveMutex();
BaseType_t xSemaphoreTake(SemaphoreHandle_t s, TickType_t ticks);
BaseType_t xSemaphoreGive(SemaphoreHandle_t s);
#define xSemaphoreTakeRecursive xSemaphoreTake
#define xSemaphoreGiveRecursive xSemaphoreGive
void vSemaphoreDelete(SemaphoreHandle_t s);

// Critical sections: one lock for all of them (they guard short table updates).
typedef struct {
  int unused;
} portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED {0}
void pcEnterCritical();
void pcExitCritical();
#define portENTER_CRITICAL(m) ((void)(m), pcEnterCritical())
#define portEXIT_CRITICAL(m) ((void)(m), pcExitCritical())
#define portENTER_CRITICAL_ISR(m) ((void)(m), pcEnterCritical())
#define portEXIT_CRITICAL_ISR(m) ((void)(m), pcExitCritical())
#define taskENTER_CRITICAL(m) ((void)(m), pcEnterCritical())
#define taskEXIT_CRITICAL(m) ((void)(m), pcExitCritical())
