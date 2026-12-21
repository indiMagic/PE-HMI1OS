#include "os.h"

#include "FreeRTOS.h"
#include "task.h"

_Static_assert(sizeof(os_task_t) >= sizeof(StaticTask_t), "os_task_t is too small");

/* With static creation the task handle is the address of its control block. */
static TaskHandle_t handle(os_task_t *task)
{
    return (TaskHandle_t)task;
}

void os_task_create(os_task_t *task, const char *name, void (*entry)(void *), void *stack,
                    size_t stack_bytes, unsigned priority)
{
    (void)xTaskCreateStatic(entry, name, stack_bytes / sizeof(StackType_t), NULL, priority,
                            stack, (StaticTask_t *)task);
}

void os_task_delete(os_task_t *task)  { vTaskDelete(handle(task)); }
void os_task_suspend(os_task_t *task) { vTaskSuspend(handle(task)); }
void os_task_resume(os_task_t *task)  { vTaskResume(handle(task)); }
void os_sleep_ms(uint32_t ms)         { vTaskDelay(pdMS_TO_TICKS(ms)); }
uint32_t os_time_ms(void)             { return (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS); }

void os_signal_from_isr(os_task_t *task)
{
    BaseType_t woken = pdFALSE;
    vTaskNotifyGiveFromISR(handle(task), &woken);
    portYIELD_FROM_ISR(woken);
}

bool os_signal_wait(uint32_t timeout_ms)
{
    return ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(timeout_ms)) != 0;
}

void os_signal_clear(void)
{
    (void)ulTaskNotifyTake(pdTRUE, 0);
}

_Noreturn void os_start(void)
{
    vTaskStartScheduler();
    for (;;) {
    }
}

void vApplicationGetIdleTaskMemory(StaticTask_t **tcb, StackType_t **stack, uint32_t *words)
{
    static StaticTask_t idle_tcb;
    static StackType_t idle_stack[configMINIMAL_STACK_SIZE];

    *tcb = &idle_tcb;
    *stack = idle_stack;
    *words = configMINIMAL_STACK_SIZE;
}
