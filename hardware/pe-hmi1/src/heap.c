/* The C heap (malloc) of the firmware: from the end of .bss up to the 2D engine's display-list
 * memory (.gpx_ram), never past it. newlib's "nosys" sbrk does not check, so a large allocation
 * would run over that memory and the stack. Locked against task switches, since the Wi-Fi
 * driver allocates from its own tasks. */
#include <errno.h>
#include <stddef.h>
#include <stdint.h>

#include "FreeRTOS.h"
#include "task.h"

extern uint8_t end[];   /* linker: start of the heap */
extern uint8_t _sgpx[]; /* linker: end of the heap */

void *_sbrk(ptrdiff_t increment)
{
    static uint8_t *top = end;
    uint8_t *old = top;

    if (increment > 0 && (size_t)increment > (size_t)(_sgpx - top)) {
        errno = ENOMEM;
        return (void *)-1;
    }
    top += increment;
    return old;
}

struct _reent;
void __malloc_lock(struct _reent *r)
{
    (void)r;
    if (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED) {
        vTaskSuspendAll();
    }
}

void __malloc_unlock(struct _reent *r)
{
    (void)r;
    if (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED) {
        (void)xTaskResumeAll();
    }
}
