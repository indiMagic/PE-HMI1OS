/* What a port calls in the kernel. */
#ifndef EMBRIN_KERNEL_H
#define EMBRIN_KERNEL_H

#include <stdint.h>

/* Creates the kernel tasks and starts the scheduler; never returns. */
_Noreturn void kernel_start(void);
/* Interrupt context: the Pod made a system call; *result receives the return value. */
void kernel_pod_syscall_isr(uint32_t number, uint32_t a0, uint32_t a1, uint32_t *result);
/* Interrupt context: the Pod faulted and must not run again. */
void kernel_pod_fault_isr(const char *kind, uint32_t address, uint32_t pc);

#endif
