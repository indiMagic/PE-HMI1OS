/* Header at the start of a native Pod image in external flash. Code and icon stay in flash
 * and execute in place; stack, variables and heap live in the Pod's RAM area; its drawing frame in a second area.
 * This is a
 * development format: the full .kpod package of POD-05 (manifest, signature, WebAssembly)
 * is not built yet. */
#ifndef EMBRIN_POD_H
#define EMBRIN_POD_H

#include <stdint.h>

#define KPOD_MAGIC 0x444F504BU /* "KPOD" as little-endian bytes */
#define KPOD_HEADER_VERSION 2
#define KPOD_ARCH_ARMV7EM 1
#define KPOD_NAME_LEN 32
#define KPOD_ICON_SIDE 96 /* icon is KPOD_ICON_SIDE squared, RGB565 */
#define KPOD_ICON_BYTES (KPOD_ICON_SIDE * KPOD_ICON_SIDE * 2)

/* All fields little-endian; 80 bytes. */
typedef struct {
    uint32_t magic;
    uint16_t header_version;
    uint16_t arch;
    uint16_t api_major;
    uint16_t api_minor;
    uint32_t flash_addr;  /* address of this header; the code is linked for it */
    uint32_t image_size;  /* bytes in flash, header included */
    uint32_t icon_offset; /* from the header */
    uint32_t ram_addr;    /* start of the Pod's RAM; the stack is at the bottom */
    uint32_t ram_size;    /* stack + variables + heap */
    uint32_t stack_size;
    uint32_t heap_size;
    uint32_t entry;       /* entry address, Thumb bit set */
    uint32_t crc32;       /* CRC-32 of the image with this field as 0; set by kpod-pack */
    char name[KPOD_NAME_LEN];
} kpod_header_t;

_Static_assert(sizeof(kpod_header_t) == 80, "kpod header layout changed");

/* A .kpod file may carry, after its image_size bytes, the offsets of every address word, so
 * it can be moved to where there is room: magic, count, CRC-32 of the offsets, offsets. */
#define KPOD_RELOC_MAGIC 0x4F4C4552U /* "RELO" */

/* The flash kept for that many bytes: whole blocks. */
static inline uint32_t kpod_span(uint32_t size, uint32_t block)
{
    return (size + block - 1U) / block * block;
}

/* Bytes of an image as it is kept in flash: with its address table, if that follows it.
 * "room" is what may be read from the image's start; it holds at least image_size bytes. */
static inline uint32_t kpod_stored_size(const uint8_t *image, uint32_t room)
{
    const uint32_t size = ((const kpod_header_t *)(const void *)image)->image_size;
    uint32_t head[3];

    if (room - size < sizeof head || size > room) {
        return size;
    }
    for (uint32_t i = 0; i < sizeof head; i++) {
        ((uint8_t *)head)[i] = image[size + i];
    }
    if (head[0] != KPOD_RELOC_MAGIC || head[1] > (room - size - (uint32_t)sizeof head) / 4U) {
        return size;
    }
    return size + (uint32_t)sizeof head + head[1] * 4U;
}

#endif
