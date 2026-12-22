/* Vector table, option-setting memory and the reset handler of the S7G2 (Cortex-M4F). */
#include <stdint.h>

#include "cm4.h"

extern uint32_t _etext, _sdata, _edata, _sbss, _ebss, _estack;
int main(void);

void Reset_Handler(void);
void Default_Handler(void);
void NMI_Handler(void) __attribute__((weak, alias("Default_Handler")));
void HardFault_Handler(void);
void MemManage_Handler(void);
void BusFault_Handler(void);
void UsageFault_Handler(void);
void SVC_Handler(void);
void DebugMon_Handler(void) __attribute__((weak, alias("Default_Handler")));
void PendSV_Handler(void);
void SysTick_Handler(void);
void PodEvent_Handler(void);

#define IRQ_COUNT 96U
/* IRQ 95 is the Pod event, raised by software. Peripheral interrupts, when a driver needs them,
 * take a slot by linking an event to it in the ICU (manual chapter 14) and naming it here. */
typedef void (*handler_t)(void);
__attribute__((section(".isr_vector"), used)) const handler_t vectors[16 + IRQ_COUNT] = {
    (handler_t)&_estack,
    Reset_Handler,
    NMI_Handler,
    HardFault_Handler,
    MemManage_Handler,
    BusFault_Handler,
    UsageFault_Handler,
    0, 0, 0, 0,
    SVC_Handler,
    DebugMon_Handler,
    0,
    PendSV_Handler,
    SysTick_Handler,
    [16 ... 16 + IRQ_COUNT - 2] = Default_Handler,
    [16 + IRQ_COUNT - 1] = PodEvent_Handler,
};

/* OFS0 and OFS1 (manual 7.2): both watchdogs off, everything else as after an erase. */
__attribute__((section(".option_setting"), used)) const uint32_t option_setting[2] = {0xFFFFFFFFUL,
                                                                                       0xFFFFFFFFUL};

void Default_Handler(void)
{
    for (;;) {
    }
}

void Reset_Handler(void)
{
    SCB_CPACR |= (0xFUL << 20); /* FPU: full access to CP10 and CP11 */
    dsb();
    isb();
    uint32_t *src = &_etext;
    for (uint32_t *dst = &_sdata; dst < &_edata;) {
        *dst++ = *src++;
    }
    for (uint32_t *dst = &_sbss; dst < &_ebss;) {
        *dst++ = 0;
    }
    SCB_VTOR = 0;
    (void)main();
    for (;;) {
    }
}
