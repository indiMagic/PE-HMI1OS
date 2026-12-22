/* The "d1" layer the TES D/AVE 2D driver (third_party/dave2d) runs on, for the S7G2's 2D Drawing
 * Engine (manual chapter 56, registers at 0x400E4000). Unified memory (the engine reads and writes
 * SRAM and SDRAM directly), no data cache to flush, and polling: the driver is opened with
 * d2_df_no_irq, so d1_queryirq is not needed. Memory comes from the heap in kernel SRAM; it is taken
 * once, when the 2D engine starts. */
#include <stdlib.h>
#include <string.h>

#include "board.h"
#include "dave_base.h"

#define DRW_BASE 0x400E4000UL
#define MSTPC_DRW (1UL << 6) /* 11.2.4 */

static int device_token;

d1_device *d1_opendevice(long flags)
{
    (void)flags;
    MSTPCRC &= ~MSTPC_DRW;
    return &device_token;
}

int d1_closedevice(d1_device *handle)
{
    (void)handle;
    MSTPCRC |= MSTPC_DRW;
    return 1;
}

int d1_getthreadid(d1_device *handle) { (void)handle; return 0; }
int d1_queryarchitecture(d1_device *handle) { (void)handle; return d1_ma_unified; }
int d1_devicesupported(d1_device *handle, int deviceid) { (void)handle; return deviceid == D1_DAVE2D; }
unsigned long d1_deviceclkfreq(d1_device *handle, int deviceid)
{
    (void)handle;
    (void)deviceid;
    return 120000000UL; /* PCLKA */
}

void d1_setregister(d1_device *handle, int deviceid, int index, long value)
{
    (void)handle;
    if (deviceid == D1_DAVE2D) {
        REG32(DRW_BASE + 4UL * (uint32_t)index) = (uint32_t)value;
    }
}

long d1_getregister(d1_device *handle, int deviceid, int index)
{
    (void)handle;
    return deviceid == D1_DAVE2D ? (long)REG32(DRW_BASE + 4UL * (uint32_t)index) : 0; /* no indirect dlists */
}

/* Heap blocks carry their size in front, for d1_memsize. */
void *d1_allocmem(unsigned int size)
{
    uint32_t *p = malloc(size + 8U);
    if (p == NULL) {
        return NULL;
    }
    p[0] = size;
    return p + 2;
}

void d1_freemem(void *ptr)
{
    if (ptr != NULL) {
        free((uint32_t *)ptr - 2);
    }
}

unsigned int d1_memsize(void *ptr) { return ptr != NULL ? ((uint32_t *)ptr)[-2] : 0U; }

/* Memory the engine reads (display lists): a pool in SRAM0 below the stack (linker: .gpx_ram), as
 * the engine's bus does not reach the high-speed SRAM the heap is in. First fit with a size word in
 * front of each block; freed blocks are reused (the driver's blocks mostly have the same size). */
extern uint8_t _sgpx[], _egpx[];
static uint8_t *gpx_next = _sgpx;
static uint32_t *gpx_free; /* list of freed blocks: [size][next] */

void *d1_allocvidmem(d1_device *handle, int memtype, unsigned int size)
{
    (void)handle;
    (void)memtype;
    size = (size + 7U) & ~7U;
    for (uint32_t **link = &gpx_free; *link != NULL; link = (uint32_t **)&(*link)[1]) {
        uint32_t *block = *link;
        if (block[0] >= size) {
            *link = (uint32_t *)block[1];
            return block + 2;
        }
    }
    /* The display list reader fetches in bursts: blocks start on 32-byte boundaries. */
    uint8_t *data = (uint8_t *)(((uintptr_t)gpx_next + 8U + 31U) & ~(uintptr_t)31U);
    if (data + size > _egpx) {
        board_log("2D engine: out of display list memory");
        return NULL;
    }
    uint32_t *block = (uint32_t *)(void *)(data - 8U);
    block[0] = size;
    gpx_next = data + size;
    return data;
}

void d1_freevidmem(d1_device *handle, int memtype, void *ptr)
{
    (void)handle;
    (void)memtype;
    if (ptr != NULL) {
        uint32_t *block = (uint32_t *)ptr - 2;
        block[1] = (uint32_t)gpx_free;
        gpx_free = block;
    }
}

int d1_queryvidmem(d1_device *handle, int memtype, int query)
{
    (void)handle;
    (void)memtype;
    (void)query;
    return 0;
}

void *d1_mapvidmem(d1_device *handle, void *ptr, int flags) { (void)handle; (void)flags; return ptr; }
int d1_unmapvidmem(d1_device *handle, void *ptr) { (void)handle; (void)ptr; return 1; }
void *d1_maptovidmem(d1_device *handle, void *ptr) { (void)handle; return ptr; }
void *d1_mapfromvidmem(d1_device *handle, void *ptr) { (void)handle; return ptr; }

int d1_copytovidmem(d1_device *handle, void *dst, const void *src, unsigned int size, int flags)
{
    (void)handle;
    (void)flags;
    memcpy(dst, src, size);
    return 1;
}

int d1_copyfromvidmem(d1_device *handle, void *dst, const void *src, unsigned int size, int flags)
{
    (void)handle;
    (void)flags;
    memcpy(dst, src, size);
    return 1;
}

int d1_cacheflush(d1_device *handle, int memtype) { (void)handle; (void)memtype; return 1; }
int d1_cacheblockflush(d1_device *handle, int memtype, const void *ptr, unsigned int size)
{
    (void)handle;
    (void)memtype;
    (void)ptr;
    (void)size;
    return 1;
}

/* Polling only (d2_df_no_irq). */
void d1_setirqhandler(d1_device *handle, int irqtype, d1_interrupt code, void *data)
{
    (void)handle;
    (void)irqtype;
    (void)code;
    (void)data;
}
d1_interrupt d1_getirqhandler(d1_device *handle, int irqtype) { (void)handle; (void)irqtype; return NULL; }
int d1_callirqhandler(d1_device *handle, int irqtype, void *irqdata)
{
    (void)handle;
    (void)irqtype;
    (void)irqdata;
    return 0;
}
void *d1_getirqdata(d1_device *handle, int irqtype) { (void)handle; (void)irqtype; return NULL; }
int d1_queryirq(d1_device *handle, int irqmask, int timeout)
{
    (void)handle;
    (void)irqmask;
    (void)timeout;
    return 0;
}

unsigned long d1_timerres(d1_device *handle) { (void)handle; return 1000UL; }
unsigned long d1_timerlimit(d1_device *handle) { (void)handle; return 0xFFFFFFFFUL; }
void d1_timerreset(d1_device *handle) { (void)handle; }
unsigned long d1_timervalue(d1_device *handle) { (void)handle; return board_ms(); }
