/* Pods kept ready to run in the internal code flash (port_pod_rom*, driver interface 0.14).
 *
 * The S7G2 runs code from its code flash at full speed (flash cache, manual 55.3); from the SDRAM it
 * is many times slower (no cache for external memory). Pods are stored on the eMMC, which cannot be
 * executed from, so a Pod larger than the fast internal SRAM is written here once, moved
 * (relocated) for its address, and runs from here; later starts find it ready.
 *
 * Layout: the firmware stays in the lower 2 MB (linker); the upper 2 MB (0x00200000..) is for
 * Pods: each store place has a 64 KB area at 0x00200000 + place * 64 KB (a Pod of several places
 * takes the areas that follow). The last 32 KB block (0x003F8000) holds a table: for each place,
 * which stored image its area was made from (size and CRC-32), so a changed Pod is written again.
 *
 * Programming (manual 55.12, 55.14; registers as found on the chip, same flash unit as the RA6):
 * FWEPROR (0x4001E416) 1 allows programming; FENTRYR (0x407FE084) 0xAA01 code flash P/E mode,
 * 0xAA00 read mode; FSADDR (0x407FE030) the address; commands written to the FACI command area
 * (0x407E0000): block erase 20h D0h, program E8h n (halfwords) data... D0h, status clear 50h;
 * FSTATR (0x407FE080) bit 15 FRDY, 14 ILGLERR, 13 ERSERR, 12 PRGERR. Writing the upper half while
 * running from the lower half is a background operation (Table 55.11), so code, interrupts and
 * the vector table keep working. */
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "board.h"
#include "embrin/port.h"
#include "memmap.h"

#define FWEPROR REG8(0x4001E416)
#define FENTRYR REG16(0x407FE084)
#define FSADDR REG32(0x407FE030)
#define FSTATR REG32(0x407FE080)
#define FACI_CMD8 REG8(0x407E0000)
#define FACI_CMD16 REG16(0x407E0000)
#define FSTATR_FRDY (1UL << 15)
#define FSTATR_ERRORS ((1UL << 14) | (1UL << 13) | (1UL << 12))

#define ROM_BASE 0x00200000UL
#define ROM_END 0x003F8000UL   /* the table block starts here */
#define TABLE_ADDR 0x003F8000UL
#define BLOCK 0x8000UL         /* 32 KB erase blocks in this half */
#define PAGE 256UL             /* programming unit */
#define PLACE_SIZE POD_STORE_BLOCK
#define TABLE_MAGIC 0x524F4D50UL /* "PMOR" */

typedef struct {
    uint32_t magic, size, crc, spare;
} tag_t;

_Static_assert(ROM_BASE + POD_STORE_COUNT * PLACE_SIZE <= ROM_END, "the Pod places do not fit the upper flash");
_Static_assert(POD_STORE_COUNT * sizeof(tag_t) <= 4U * PAGE, "the table does not fit four pages");

static uint32_t crc32(const uint8_t *p, uint32_t n)
{
    uint32_t c = 0xFFFFFFFFU;
    while (n--) {
        c ^= *p++;
        for (int k = 0; k < 8; k++) {
            c = (c >> 1) ^ (0xEDB88320U & (0U - (c & 1U)));
        }
    }
    return ~c;
}

static bool wait_ready(uint32_t ms)
{
    const uint32_t start = board_ms();
    while ((FSTATR & FSTATR_FRDY) == 0U) {
        if (board_ms() - start > ms) {
            return false;
        }
    }
    return (FSTATR & FSTATR_ERRORS) == 0U;
}

static void enter(void)
{
    FWEPROR = 0x01;
    FENTRYR = 0xAA01;
    while (FENTRYR != 0x0001U) {
    }
}

static void leave(void)
{
    if ((FSTATR & FSTATR_ERRORS) != 0U) {
        FACI_CMD8 = 0x50; /* status clear */
    }
    FENTRYR = 0xAA00;
    while (FENTRYR != 0x0000U) {
    }
    FWEPROR = 0x02;
    /* The flash cache may hold what was there before. */
    FCACHE_FCACHEE = 0;
    FCACHE_FCACHEIV = 1;
    for (uint32_t guard = 100000; (FCACHE_FCACHEIV & 1U) != 0 && --guard;) {
    }
    FCACHE_FCACHEE = 1;
}

/* Only the Pod half: never the firmware. */
static bool ours(uint32_t addr, uint32_t len)
{
    return addr >= ROM_BASE && addr + len <= 0x00400000UL && addr + len >= addr;
}

static bool erase_block(uint32_t addr)
{
    if (!ours(addr, BLOCK) || (addr & (BLOCK - 1U)) != 0) {
        return false;
    }
    FSADDR = addr;
    FACI_CMD8 = 0x20;
    FACI_CMD8 = 0xD0;
    return wait_ready(1000);
}

static bool program_page(uint32_t addr, const uint8_t *src)
{
    if (!ours(addr, PAGE) || (addr & (PAGE - 1U)) != 0) {
        return false;
    }
    FSADDR = addr;
    FACI_CMD8 = 0xE8;
    FACI_CMD8 = (uint8_t)(PAGE / 2U);
    for (uint32_t i = 0; i < PAGE; i += 2) {
        FACI_CMD16 = (uint16_t)(src[i] | (src[i + 1] << 8));
    }
    FACI_CMD8 = 0xD0;
    return wait_ready(100);
}

/* Erases what "len" bytes at "addr" need and programs them (the end padded with FFh). */
static bool write_range(uint32_t addr, const uint8_t *src, uint32_t len)
{
    bool ok = true;
    enter();
    for (uint32_t b = addr; ok && b < addr + len; b += BLOCK) {
        ok = erase_block(b);
    }
    uint8_t page[PAGE];
    for (uint32_t off = 0; ok && off < len; off += PAGE) {
        const uint32_t n = len - off < PAGE ? len - off : PAGE;
        memset(page, 0xFF, sizeof page);
        memcpy(page, src + off, n);
        ok = program_page(addr + off, page);
    }
    leave();
    return ok;
}

static const tag_t *table(void) { return (const tag_t *)TABLE_ADDR; }

static bool write_tag(uint32_t place, const tag_t *t)
{
    uint8_t copy[4U * PAGE];
    memcpy(copy, (const void *)TABLE_ADDR, sizeof copy);
    memcpy(copy + place * sizeof(tag_t), t, sizeof *t);
    return write_range(TABLE_ADDR, copy, sizeof copy);
}

/* ---- Driver interface ---- */

uint8_t *port_pod_rom(uint32_t place, uint32_t stored_size)
{
    const uint32_t places = (stored_size + PLACE_SIZE - 1U) / PLACE_SIZE;
    if (place >= POD_STORE_COUNT || stored_size == 0U || place + places > POD_STORE_COUNT) {
        return NULL;
    }
    return (uint8_t *)(ROM_BASE + place * PLACE_SIZE);
}

bool port_pod_rom_current(uint32_t place, const uint8_t *image, uint32_t stored_size)
{
    if (port_pod_rom(place, stored_size) == NULL) {
        return false;
    }
    const tag_t *t = &table()[place];
    return t->magic == TABLE_MAGIC && t->size == stored_size && t->crc == crc32(image, stored_size);
}

bool port_pod_rom_write(uint32_t place, const uint8_t *code, uint32_t stored_size, const uint8_t *image)
{
    uint8_t *at = port_pod_rom(place, stored_size);
    if (at == NULL) {
        return false;
    }
    const uint32_t start = board_ms();
    /* The tag goes first as "not made", the code next, the real tag last: a power cut in between
     * leaves a place that is written again at the next start. */
    const tag_t none = {0, 0, 0, 0};
    const tag_t made = {TABLE_MAGIC, stored_size, crc32(image, stored_size), 0};
    const bool ok = write_tag(place, &none) && write_range((uint32_t)at, code, stored_size) &&
                    memcmp(at, code, stored_size) == 0 && write_tag(place, &made);
    board_log("Pod written to the internal flash at 0x%08lX: %lu KB in %lu ms%s", (unsigned long)at,
              (unsigned long)(stored_size / 1024U), (unsigned long)(board_ms() - start), ok ? "" : " - FAILED");
    return ok;
}
