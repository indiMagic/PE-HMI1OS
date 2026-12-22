/* CMSIS-RTOS2 calls for the QCA400x Wi-Fi driver, on FreeRTOS (see cmsis_os2.h). Memory for
 * threads, event flags and semaphores comes from the heap when the driver starts (malloc), so the
 * Wi-Fi driver takes no RAM while it is off. Only task code may call these (no interrupts). */
#include "cmsis_os2.h"

#include <stdlib.h>
#include <string.h>

#include "FreeRTOS.h"
#include "event_groups.h"
#include "semphr.h"
#include "task.h"

#include "board.h"
#include "cm4.h"

/* FreeRTOS priorities of the board: Pod 1, heartbeat 2, supervisor 3. The driver's threads ask
 * for "above normal" and get the top priority (4); they spend nearly all their time waiting. */
static UBaseType_t to_freertos(osPriority_t p)
{
    if (p >= osPriorityAboveNormal) {
        return configMAX_PRIORITIES - 1U;
    }
    if (p >= osPriorityNormal) {
        return 3U;
    }
    return 2U;
}

static osPriority_t from_freertos(UBaseType_t p)
{
    if (p >= configMAX_PRIORITIES - 1U) {
        return osPriorityAboveNormal;
    }
    return p >= 3U ? osPriorityNormal : osPriorityBelowNormal;
}

static TickType_t to_ticks(uint32_t timeout)
{
    return timeout == osWaitForever ? portMAX_DELAY : (TickType_t)timeout; /* 1 tick = 1 ms */
}

/* ---- Threads ---- */

typedef struct {
    StaticTask_t tcb; /* first: the handle is the address of the control block */
    StackType_t stack[];
} thread_t;

osThreadId_t osThreadNew(osThreadFunc_t func, void *argument, const osThreadAttr_t *attr)
{
    uint32_t bytes = (attr != NULL && attr->stack_size != 0U) ? attr->stack_size : 4096U;
    bytes = (bytes + 7U) & ~7U;
    thread_t *t = malloc(sizeof(thread_t) + bytes);
    if (t == NULL) {
        return NULL;
    }
    const char *name = (attr != NULL && attr->name != NULL) ? attr->name : "wifi";
    const osPriority_t prio = (attr != NULL && attr->priority != osPriorityNone) ? attr->priority : osPriorityNormal;
    TaskHandle_t h = xTaskCreateStatic(func, name, bytes / sizeof(StackType_t), argument, to_freertos(prio),
                                       t->stack, &t->tcb);
    if (h == NULL) {
        free(t);
    }
    return h;
}

osThreadId_t osThreadGetId(void) { return xTaskGetCurrentTaskHandle(); }

osPriority_t osThreadGetPriority(osThreadId_t thread_id)
{
    return thread_id == NULL ? osPriorityError : from_freertos(uxTaskPriorityGet(thread_id));
}

osStatus_t osThreadSetPriority(osThreadId_t thread_id, osPriority_t priority)
{
    if (thread_id == NULL) {
        return osErrorParameter;
    }
    vTaskPrioritySet(thread_id, to_freertos(priority));
    return osOK;
}

osStatus_t osThreadSuspend(osThreadId_t thread_id)
{
    vTaskSuspend(thread_id);
    return osOK;
}

osStatus_t osThreadResume(osThreadId_t thread_id)
{
    vTaskResume(thread_id);
    return osOK;
}

osStatus_t osThreadTerminate(osThreadId_t thread_id)
{
    if (thread_id == NULL) {
        return osErrorParameter;
    }
    if (thread_id == xTaskGetCurrentTaskHandle()) {
        vTaskDelete(NULL); /* its memory stays: it cannot be freed by the thread that uses it */
        return osOK;
    }
    vTaskDelete(thread_id); /* another thread: taken off every list at once, so it can be freed */
    free(thread_id);
    return osOK;
}

osStatus_t osDelay(uint32_t ticks)
{
    vTaskDelay(ticks == 0U ? 1U : (TickType_t)ticks);
    return osOK;
}

uint32_t osKernelGetTickCount(void) { return (uint32_t)xTaskGetTickCount(); }
uint32_t osKernelGetTickFreq(void) { return configTICK_RATE_HZ; }
uint32_t osKernelGetSysTimerCount(void) { return DWT_CYCCNT; } /* board_cycles_init started it */
uint32_t osKernelGetSysTimerFreq(void) { return CPU_HZ; }

/* ---- Event flags ---- */

osEventFlagsId_t osEventFlagsNew(const osEventFlagsAttr_t *attr)
{
    (void)attr;
    StaticEventGroup_t *g = malloc(sizeof *g);
    return g == NULL ? NULL : xEventGroupCreateStatic(g);
}

uint32_t osEventFlagsSet(osEventFlagsId_t ef_id, uint32_t flags)
{
    if (ef_id == NULL || (flags & 0xFF000000U) != 0U) {
        return osFlagsErrorParameter;
    }
    return (uint32_t)xEventGroupSetBits(ef_id, flags);
}

uint32_t osEventFlagsClear(osEventFlagsId_t ef_id, uint32_t flags)
{
    if (ef_id == NULL || (flags & 0xFF000000U) != 0U) {
        return osFlagsErrorParameter;
    }
    return (uint32_t)xEventGroupClearBits(ef_id, flags);
}

uint32_t osEventFlagsWait(osEventFlagsId_t ef_id, uint32_t flags, uint32_t options, uint32_t timeout)
{
    if (ef_id == NULL || flags == 0U || (flags & 0xFF000000U) != 0U) {
        return osFlagsErrorParameter;
    }
    const bool all = (options & osFlagsWaitAll) != 0U;
    const bool clear = (options & osFlagsNoClear) == 0U;
    const uint32_t got = (uint32_t)xEventGroupWaitBits(ef_id, flags, clear ? pdTRUE : pdFALSE,
                                                       all ? pdTRUE : pdFALSE, to_ticks(timeout));
    const bool met = all ? (got & flags) == flags : (got & flags) != 0U;
    if (!met) {
        return timeout == 0U ? osFlagsErrorResource : osFlagsErrorTimeout;
    }
    return got;
}

osStatus_t osEventFlagsDelete(osEventFlagsId_t ef_id)
{
    if (ef_id == NULL) {
        return osErrorParameter;
    }
    vEventGroupDelete(ef_id);
    free(ef_id);
    return osOK;
}

/* ---- Semaphores ---- */

osSemaphoreId_t osSemaphoreNew(uint32_t max_count, uint32_t initial_count, const osSemaphoreAttr_t *attr)
{
    (void)attr;
    if (max_count == 0U || initial_count > max_count) {
        return NULL;
    }
    StaticSemaphore_t *s = malloc(sizeof *s);
    return s == NULL ? NULL : xSemaphoreCreateCountingStatic(max_count, initial_count, s);
}

osStatus_t osSemaphoreAcquire(osSemaphoreId_t semaphore_id, uint32_t timeout)
{
    if (semaphore_id == NULL) {
        return osErrorParameter;
    }
    if (xSemaphoreTake((SemaphoreHandle_t)semaphore_id, to_ticks(timeout)) == pdTRUE) {
        return osOK;
    }
    return timeout == 0U ? osErrorResource : osErrorTimeout;
}

osStatus_t osSemaphoreRelease(osSemaphoreId_t semaphore_id)
{
    if (semaphore_id == NULL) {
        return osErrorParameter;
    }
    return xSemaphoreGive((SemaphoreHandle_t)semaphore_id) == pdTRUE ? osOK : osErrorResource;
}

osStatus_t osSemaphoreDelete(osSemaphoreId_t semaphore_id)
{
    if (semaphore_id == NULL) {
        return osErrorParameter;
    }
    vSemaphoreDelete((SemaphoreHandle_t)semaphore_id);
    free(semaphore_id);
    return osOK;
}
