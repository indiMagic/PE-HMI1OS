/* Thin OS abstraction over FreeRTOS (KRN-03). */
#ifndef EMBRIN_OS_H
#define EMBRIN_OS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint64_t storage[32];
} os_task_t;

void os_task_create(os_task_t *task, const char *name, void (*entry)(void *), void *stack,
                    size_t stack_bytes, unsigned priority);
void os_task_delete(os_task_t *task);
void os_task_suspend(os_task_t *task);
void os_task_resume(os_task_t *task);
void os_sleep_ms(uint32_t ms);
uint32_t os_time_ms(void);
void os_signal_from_isr(os_task_t *task);
bool os_signal_wait(uint32_t timeout_ms); /* waits for a signal to the calling task */
void os_signal_clear(void);
_Noreturn void os_start(void);

#endif
