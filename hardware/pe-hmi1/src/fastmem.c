/* memcpy and memset for the PE-HMI1 firmware. newlib-nano's versions move one byte at a time,
 * which made a frame copy (750 KB, SDRAM to SDRAM) take 126 ms. These move 32-bit words, eight at a
 * time, when source and destination are equally aligned; they replace the library's at link time.
 * The compiler must not turn these loops back into calls to themselves. */
#include <stddef.h>
#include <stdint.h>

#define NO_LOOP_TO_CALL __attribute__((optimize("no-tree-loop-distribute-patterns")))

NO_LOOP_TO_CALL void *memcpy(void *restrict dst, const void *restrict src, size_t n)
{
    uint8_t *d = dst;
    const uint8_t *s = src;

    if ((((uintptr_t)d ^ (uintptr_t)s) & 3U) == 0) {
        while (n != 0 && ((uintptr_t)d & 3U) != 0) {
            *d++ = *s++;
            n--;
        }
        uint32_t *dw = (uint32_t *)(void *)d;
        const uint32_t *sw = (const uint32_t *)(const void *)s;
        while (n >= 32U) {
            const uint32_t a = sw[0], b = sw[1], c = sw[2], e = sw[3];
            const uint32_t f = sw[4], g = sw[5], h = sw[6], i = sw[7];
            dw[0] = a; dw[1] = b; dw[2] = c; dw[3] = e;
            dw[4] = f; dw[5] = g; dw[6] = h; dw[7] = i;
            dw += 8;
            sw += 8;
            n -= 32U;
        }
        while (n >= 4U) {
            *dw++ = *sw++;
            n -= 4U;
        }
        d = (uint8_t *)dw;
        s = (const uint8_t *)sw;
    } else if ((((uintptr_t)d ^ (uintptr_t)s) & 1U) == 0) {
        if (n != 0 && ((uintptr_t)d & 1U) != 0) {
            *d++ = *s++;
            n--;
        }
        uint16_t *dh = (uint16_t *)(void *)d;
        const uint16_t *sh = (const uint16_t *)(const void *)s;
        while (n >= 2U) {
            *dh++ = *sh++;
            n -= 2U;
        }
        d = (uint8_t *)dh;
        s = (const uint8_t *)sh;
    }
    while (n != 0) {
        *d++ = *s++;
        n--;
    }
    return dst;
}

NO_LOOP_TO_CALL void *memset(void *dst, int value, size_t n)
{
    uint8_t *d = dst;
    const uint8_t v = (uint8_t)value;

    while (n != 0 && ((uintptr_t)d & 3U) != 0) {
        *d++ = v;
        n--;
    }
    const uint32_t w = v * 0x01010101U;
    uint32_t *dw = (uint32_t *)(void *)d;
    while (n >= 32U) {
        dw[0] = w; dw[1] = w; dw[2] = w; dw[3] = w;
        dw[4] = w; dw[5] = w; dw[6] = w; dw[7] = w;
        dw += 8;
        n -= 32U;
    }
    while (n >= 4U) {
        *dw++ = w;
        n -= 4U;
    }
    d = (uint8_t *)dw;
    while (n != 0) {
        *d++ = v;
        n--;
    }
    return dst;
}
