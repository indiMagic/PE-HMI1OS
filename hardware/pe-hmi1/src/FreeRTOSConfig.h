#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H

#include <stdint.h>

extern uint32_t SystemCoreClock;
void port_on_task_switch(const void *task);
_Noreturn void board_panic(void);

#define configUSE_PREEMPTION                    1
#define configUSE_IDLE_HOOK                     0
#define configUSE_TICK_HOOK                     0
#define configCPU_CLOCK_HZ                      SystemCoreClock
#define configTICK_RATE_HZ                      1000
#define configMAX_PRIORITIES                    5
#define configMINIMAL_STACK_SIZE                256
#define configMAX_TASK_NAME_LEN                 12
#define configUSE_16_BIT_TICKS                  0
#define configUSE_TASK_NOTIFICATIONS            1
#define configSUPPORT_STATIC_ALLOCATION         1
#define configSUPPORT_DYNAMIC_ALLOCATION        0

#define INCLUDE_vTaskDelay                      1
#define INCLUDE_vTaskDelete                     1
#define INCLUDE_vTaskSuspend                    1
#define INCLUDE_xTaskGetSchedulerState          1
/* For the Wi-Fi driver's CMSIS-RTOS2 calls (src/wifi/cmsis_os2.c): semaphores and event groups. */
#define configUSE_COUNTING_SEMAPHORES           1
#define INCLUDE_uxTaskPriorityGet               1
#define INCLUDE_vTaskPrioritySet                1
#define INCLUDE_xTaskGetCurrentTaskHandle       1

/* 4 priority bits. Interrupts that call FreeRTOS must use priority 5 to 15. */
#define configKERNEL_INTERRUPT_PRIORITY         (15 << 4)
#define configMAX_SYSCALL_INTERRUPT_PRIORITY    (5 << 4)

#define configASSERT(x)                         do { if (!(x)) board_panic(); } while (0)
/* The Pod task runs unprivileged; everything else runs privileged. */
#define traceTASK_SWITCHED_IN()                 port_on_task_switch(pxCurrentTCB)

#define xPortPendSVHandler                      PendSV_Handler

#endif
