/* Host test for kernel/pod_image.c.
 * gcc -std=c11 -Ikernel/include -Ikernel tests/test_pod_image.c kernel/pod_image.c -o test && ./test */
#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "embrin/kgate.h"
#include "pod_image.h"

#define FLASH 0x97000000U
#define RAM 0xD0400000U
#define SIZE (80U + KPOD_ICON_BYTES + 16U)

static union {
    kpod_header_t h;
    uint8_t bytes[SIZE];
} image;

static const kpod_limits_t limits = {FLASH, 0x40000, RAM, 0x400000, KPOD_ARCH_ARMV7EM};

static uint32_t crc32(const uint8_t *p, uint32_t n)
{
    uint32_t crc = 0xFFFFFFFFU;
    while (n--) {
        crc ^= *p++;
        for (int i = 0; i < 8; i++) {
            crc = (crc >> 1) ^ (0xEDB88320U & (0U - (crc & 1U)));
        }
    }
    return ~crc;
}

static void make(void)
{
    memset(&image, 0, sizeof image);
    image.h = (kpod_header_t){KPOD_MAGIC, KPOD_HEADER_VERSION, KPOD_ARCH_ARMV7EM, KG_API_MAJOR,
                              KG_API_MINOR, FLASH, SIZE, 80, RAM, 8192, 4096, 4096,
                              FLASH + SIZE - 15, 0, "T"};
}

static const char *check(void)
{
    image.h.crc32 = 0;
    image.h.crc32 = crc32(image.bytes, SIZE);
    return kpod_check(image.bytes, &limits);
}

#define REJECTS(change) do { make(); change; assert(check() != NULL); } while (0)

int main(void)
{
    make();
    assert(check() == NULL);
    image.bytes[SIZE - 1] ^= 1; /* corrupt after the CRC was set */
    assert(kpod_check(image.bytes, &limits) != NULL);

    REJECTS(image.h.magic = 0);
    REJECTS(image.h.arch = 9);
    REJECTS(image.h.api_minor = KG_API_MINOR + 1);
    REJECTS(image.h.flash_addr = FLASH + 0x40000);
    REJECTS(image.h.image_size = 10);
    REJECTS(image.h.ram_addr = 0x20000000);
    REJECTS(image.h.ram_size = 0x800000);
    REJECTS(image.h.stack_size = 16384);
    REJECTS(image.h.heap_size = 8192);
    REJECTS(image.h.icon_offset = SIZE);
    REJECTS(image.h.entry = 0x24000001);
    REJECTS(image.h.entry = FLASH + 72);
    REJECTS(memset(image.h.name, 'x', sizeof image.h.name));

    /* Flash is kept in whole blocks. */
    const uint32_t block = 128U * 1024U;
    assert(kpod_span(1, block) == block && kpod_span(block, block) == block);
    assert(kpod_span(block + 1U, block) == 2U * block);

    /* Moving an image: the listed words and the header follow it, and the checksum holds. */
    static uint8_t file[SIZE + 16];
    make();
    image.h.entry = (FLASH + 100) | 1U;
    assert(check() == NULL);
    memcpy(file, image.bytes, SIZE);
    const uint32_t offsets[1] = {offsetof(kpod_header_t, entry)};
    const uint32_t head[3] = {KPOD_RELOC_MAGIC, 1,
                              crc32((const uint8_t *)offsets, sizeof offsets)};
    memcpy(file + SIZE, head, sizeof head);
    memcpy(file + SIZE + 12, offsets, sizeof offsets);
    assert(kpod_relocate(file, SIZE, FLASH + 0x20000) != NULL); /* no table */
    assert(kpod_relocate(file, sizeof file, FLASH + 0x20000) == NULL);
    kpod_header_t moved;
    memcpy(&moved, file, sizeof moved);
    assert(moved.flash_addr == FLASH + 0x20000 && moved.entry == ((FLASH + 0x20064) | 1U));
    kpod_limits_t there = limits;
    there.flash_addr = FLASH + 0x20000;
    assert(kpod_check(file, &there) == NULL);
    there.block = 0x20000;
    there.offset = 0x20000;
    assert(kpod_check(file, &there) == NULL);
    there.flash_size = 0x1000;
    assert(kpod_check(file, &there) != NULL);
    file[SIZE + 12] ^= 4; /* damaged table */
    assert(kpod_relocate(file, sizeof file, FLASH) != NULL);

    assert(kpod_range_ok(RAM, 4, RAM, 16));
    assert(kpod_range_ok(RAM + 12, 4, RAM, 16));
    assert(!kpod_range_ok(RAM + 13, 4, RAM, 16));
    assert(!kpod_range_ok(RAM - 1, 1, RAM, 16));
    assert(!kpod_range_ok(RAM + 8, 0xFFFFFFFFU, RAM, 16));
    puts("pod_image: all tests passed");
    return 0;
}
