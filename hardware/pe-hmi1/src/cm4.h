/* The few Cortex-M4 core registers the port needs (Arm v7-M Architecture Reference Manual).
 * Written here instead of pulling in a vendor header. */
#ifndef CM4_H
#define CM4_H

#include <stdint.h>

#define REG32(a) (*(volatile uint32_t *)(a))
#define REG16(a) (*(volatile uint16_t *)(a))
#define REG8(a) (*(volatile uint8_t *)(a))

#define SYST_CSR REG32(0xE000E010)
#define SYST_RVR REG32(0xE000E014)
#define SYST_CVR REG32(0xE000E018)
#define NVIC_ISER(n) REG32(0xE000E100 + 4U * (n))
#define NVIC_ISPR(n) REG32(0xE000E200 + 4U * (n))
#define NVIC_IPR(n) REG8(0xE000E400 + (n))
#define SCB_VTOR REG32(0xE000ED08)
#define SCB_SHCSR REG32(0xE000ED24)
#define SCB_CFSR REG32(0xE000ED28)
#define SCB_HFSR REG32(0xE000ED2C)
#define SCB_MMFAR REG32(0xE000ED34)
#define SCB_BFAR REG32(0xE000ED38)
#define SCB_AIRCR REG32(0xE000ED0C)
#define SCB_CPACR REG32(0xE000ED88)
#define FPU_FPCCR REG32(0xE000EF34)
#define DEMCR REG32(0xE000EDFC)
#define DWT_CTRL REG32(0xE0001000)
#define DWT_CYCCNT REG32(0xE0001004)
#define MPU_TYPE REG32(0xE000ED90)
#define MPU_CTRL REG32(0xE000ED94)
#define MPU_RNR REG32(0xE000ED98)
#define MPU_RBAR REG32(0xE000ED9C)
#define MPU_RASR REG32(0xE000EDA0)

#define NVIC_PRIO_BITS 4U

static inline void dsb(void) { __asm volatile("dsb 0xF" ::: "memory"); }
static inline void isb(void) { __asm volatile("isb 0xF" ::: "memory"); }
static inline void irq_enable(void) { __asm volatile("cpsie i" ::: "memory"); }
static inline void irq_disable(void) { __asm volatile("cpsid i" ::: "memory"); }
static inline uint32_t control_get(void)
{
    uint32_t v;
    __asm volatile("mrs %0, control" : "=r"(v));
    return v;
}
static inline void control_set(uint32_t v) { __asm volatile("msr control, %0" ::"r"(v) : "memory"); }

static inline void nvic_set_priority(uint32_t irq, uint8_t priority)
{
    NVIC_IPR(irq) = (uint8_t)(priority << (8U - NVIC_PRIO_BITS));
}
static inline void nvic_enable(uint32_t irq) { NVIC_ISER(irq >> 5) = 1U << (irq & 31U); }
static inline void nvic_pend(uint32_t irq) { NVIC_ISPR(irq >> 5) = 1U << (irq & 31U); }

#endif
