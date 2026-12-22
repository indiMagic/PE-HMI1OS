/* Pod store, embrin.cfg and the file area on the eMMC (core storage: starts before embrin.cfg is read).
 * The eMMC cannot be executed from or read through a pointer, so the Pod places and the two config
 * copies are kept as a mirror in SDRAM, loaded once at start and written through to the eMMC on every
 * change. A Pod is copied from the mirror into the one Pod slot when it starts (port_pod_exec).
 * eMMC layout, in 512-byte sectors (STORE_LBA = 16 MB into the card):
 *   STORE_LBA - 1   signature "EMBRSTOR" (a card without it is formatted: every place blank)
 *   STORE_LBA       the Pod places, 30 x 128 sectors
 *   STORE_CFG       the two embrin.cfg copies, 2 x 64 sectors
 *   STORE_FS        the file area for littlefs, 1 MB as 256 blocks of 4 KB */
#include <stdio.h>
#include <string.h>

#include "board.h"
#include "embrin/kgate.h"
#include "embrin/pod.h"
#include "embrin/port.h"
#include "emmc.h"
#include "memmap.h"
#include "port_s7g2.h"

#define STORE_LBA 0x8000U /* 16 MB into the card */
#define SECTOR 512U
#define PLACE_SECTORS (POD_STORE_BLOCK / SECTOR)
#define STORE_CFG (STORE_LBA + 0x1000U)
#define CONFIG_SECTORS (CONFIG_COPY_SIZE / SECTOR)
#define STORE_FS (STORE_LBA + 0x2000U)
#define FS_BLOCK 4096U
#define FS_BLOCKS 256U
#define SIGNATURE_LBA (STORE_LBA - 1U)

_Static_assert(PLACE_SECTORS * POD_STORE_COUNT <= 0x1000U, "the Pod places overlap the config copies");

static bool store_ready, store_tried;

static uint8_t *mirror(void) { return (uint8_t *)POD_STORE_ADDR; }
static uint8_t *config_copy(uint32_t copy) { return (uint8_t *)CONFIG_COPY_ADDR + copy * CONFIG_COPY_SIZE; }

static bool fill_blank(uint32_t lba, uint32_t sectors)
{
    static uint8_t blank[SECTOR * 8U] __attribute__((aligned(4)));
    static bool made;

    if (!made) {
        memset(blank, 0xFF, sizeof blank);
        made = true;
    }
    while (sectors > 0) {
        const uint32_t n = sectors < 8U ? sectors : 8U;
        if (!emmc_write(lba, blank, n)) {
            return false;
        }
        lba += n;
        sectors -= n;
    }
    return true;
}

static bool format_card(void)
{
    static const char sig[16] = "EMBRSTOR";
    static uint8_t sector[SECTOR] __attribute__((aligned(4)));

    port_log("Store: new card, preparing the Pod places");
    if (!fill_blank(STORE_LBA, PLACE_SECTORS * POD_STORE_COUNT) ||
        !fill_blank(STORE_CFG, 2U * CONFIG_SECTORS) || !fill_blank(STORE_FS, FS_BLOCKS * FS_BLOCK / SECTOR)) {
        return false;
    }
    memset(sector, 0, sizeof sector);
    memcpy(sector, sig, sizeof sig);
    return emmc_write(SIGNATURE_LBA, sector, 1);
}

/* Starts the eMMC and loads the mirror. Called by the first storage function that needs it. */
static bool store_start(void)
{
    static uint8_t sector[SECTOR] __attribute__((aligned(4)));

    if (store_ready || store_tried) {
        return store_ready;
    }
    store_tried = true;
    memset(mirror(), 0, POD_STORE_BLOCK * POD_STORE_COUNT); /* no card: no Pods */
    memset(config_copy(0), 0, 2U * CONFIG_COPY_SIZE);
    if (!emmc_init()) {
        port_log("Store: eMMC does not answer");
        return false;
    }
    char line[64];
    snprintf(line, sizeof line, "Store: eMMC %lu MB", (unsigned long)(emmc_sectors() / 2048U));
    port_log(line);
    if (emmc_sectors() < STORE_FS + FS_BLOCKS * FS_BLOCK / SECTOR) {
        port_log("Store: the card is too small");
        return false;
    }
    if (!emmc_read(SIGNATURE_LBA, sector, 1)) {
        return false;
    }
    if (memcmp(sector, "EMBRSTOR", 8) != 0 && !format_card()) {
        port_log("Store: preparing the card failed");
        return false;
    }
    if (!emmc_read(STORE_LBA, mirror(), PLACE_SECTORS * POD_STORE_COUNT) ||
        !emmc_read(STORE_CFG, config_copy(0), CONFIG_SECTORS) ||
        !emmc_read(STORE_CFG + CONFIG_SECTORS, config_copy(1), CONFIG_SECTORS)) {
        port_log("Store: reading the card failed");
        return false;
    }
    store_ready = true;
    return true;
}

void port_store_init(void) { (void)store_start(); }

/* ---- Pod places ---- */

uint32_t port_pod_store_count(void) { return POD_STORE_COUNT; }

uint8_t *port_pod_store(uint32_t index, uint32_t *size)
{
    if (index >= POD_STORE_COUNT) {
        *size = 0;
        return NULL;
    }
    (void)store_start();
    *size = (POD_STORE_COUNT - index) * POD_STORE_BLOCK; /* room to the end, as the kernel expects */
    return mirror() + index * POD_STORE_BLOCK;
}

/* Every Pod is linked for the one slot. */
uint32_t port_pod_link(const uint8_t *image)
{
    (void)image;
    return POD_SLOT_ADDR;
}

const uint8_t *port_pod_exec(const uint8_t *image, uint32_t size)
{
    if (size == 0 || size > POD_SLOT_SIZE) {
        return NULL;
    }
    memcpy((void *)POD_SLOT_ADDR, image, size); /* the slot is 16 MB: one MPU region, executable */
    return (const uint8_t *)POD_SLOT_ADDR;
}

/* Writes "bytes" from the mirror at the start of a place to the eMMC, rounded up to sectors. */
static bool flush(uint32_t index, uint32_t offset, uint32_t bytes)
{
    const uint32_t first = offset / SECTOR, last = (offset + bytes + SECTOR - 1U) / SECTOR;
    return emmc_write(STORE_LBA + index * PLACE_SECTORS + first, mirror() + index * POD_STORE_BLOCK + first * SECTOR,
                      last - first);
}

static bool blank_blocks(uint32_t index, uint32_t blocks)
{
    if (!store_start() || index + blocks > POD_STORE_COUNT) {
        return false;
    }
    memset(mirror() + index * POD_STORE_BLOCK, 0xFF, blocks * POD_STORE_BLOCK);
    return flush(index, 0, blocks * POD_STORE_BLOCK);
}

static uint32_t blocks_of(uint32_t bytes) { return (bytes + POD_STORE_BLOCK - 1U) / POD_STORE_BLOCK; }

bool port_pod_store_erase(uint32_t index)
{
    return blank_blocks(index, 1);
}

/* Checks that the card holds what the mirror holds, a run of sectors at a time. */
static bool verify(uint32_t index, uint32_t offset, uint32_t bytes)
{
    static uint8_t back[SECTOR * 8U] __attribute__((aligned(4)));
    const uint32_t first = offset / SECTOR, last = (offset + bytes + SECTOR - 1U) / SECTOR;
    const uint8_t *want = mirror() + index * POD_STORE_BLOCK + first * SECTOR;

    for (uint32_t s = first; s < last;) {
        const uint32_t n = last - s < 8U ? last - s : 8U;
        if (!emmc_read(STORE_LBA + index * PLACE_SECTORS + s, back, n) ||
            memcmp(back, want + (s - first) * SECTOR, n * SECTOR) != 0) {
            return false;
        }
        s += n;
    }
    return true;
}

bool port_pod_store_write(uint32_t index, const uint8_t *image, uint32_t size)
{
    const uint32_t blocks = blocks_of(size);

    if (size == 0 || !blank_blocks(index, blocks)) {
        return false;
    }
    memcpy(mirror() + index * POD_STORE_BLOCK, image, size);
    return flush(index, 0, size) && verify(index, 0, size);
}

bool port_pod_store_begin(uint32_t index, uint32_t size) { return size != 0 && blank_blocks(index, blocks_of(size)); }

bool port_pod_store_append(uint32_t index, uint32_t offset, const uint8_t *data, uint32_t size)
{
    if (!store_ready || index >= POD_STORE_COUNT || offset + size > (POD_STORE_COUNT - index) * POD_STORE_BLOCK) {
        return false;
    }
    memcpy(mirror() + index * POD_STORE_BLOCK + offset, data, size);
    return flush(index, offset, size) && verify(index, offset, size);
}

void port_pod_store_abort(uint32_t index, uint32_t size) { (void)blank_blocks(index, blocks_of(size)); }

uint32_t port_flash_blocks(void) { return POD_STORE_COUNT; }
bool port_flash_erase_block(uint32_t index) { return blank_blocks(index, 1); }

/* ---- embrin.cfg: two copies, each in its own 32 KB area ---- */

const uint8_t *port_config(uint32_t copy, uint32_t *size)
{
    if (copy > 1U || !store_start()) {
        *size = 0;
        return NULL;
    }
    *size = CONFIG_COPY_SIZE;
    return config_copy(copy);
}

bool port_config_write(uint32_t copy, const void *data, uint32_t size)
{
    if (copy > 1U || size == 0 || size > CONFIG_COPY_SIZE || !store_start()) {
        return false;
    }
    uint8_t *to = config_copy(copy);
    memset(to, 0xFF, CONFIG_COPY_SIZE);
    memcpy(to, data, size);
    const uint32_t sectors = (size + SECTOR - 1U) / SECTOR;
    static uint8_t back[SECTOR] __attribute__((aligned(4)));
    const uint32_t lba = STORE_CFG + copy * CONFIG_SECTORS;
    /* the rest of the copy is blank so an old longer text cannot be mistaken for part of this one */
    if (!emmc_write(lba, to, CONFIG_SECTORS)) {
        return false;
    }
    for (uint32_t s = 0; s < sectors; s++) {
        if (!emmc_read(lba + s, back, 1) || memcmp(back, to + s * SECTOR, SECTOR) != 0) {
            return false;
        }
    }
    return true;
}

/* ---- File area: 256 blocks of 4 KB, read and written a sector at a time ---- */

uint32_t port_fs_blocks(uint32_t *block_size)
{
    *block_size = FS_BLOCK;
    return store_start() ? FS_BLOCKS : 0U;
}

static uint8_t fs_sector[SECTOR] __attribute__((aligned(4)));
static uint32_t fs_sector_lba = 0xFFFFFFFFU;

static bool fs_load(uint32_t lba)
{
    if (lba != fs_sector_lba) {
        fs_sector_lba = 0xFFFFFFFFU;
        if (!emmc_read(lba, fs_sector, 1)) {
            return false;
        }
        fs_sector_lba = lba;
    }
    return true;
}

bool port_fs_read(uint32_t block, uint32_t offset, void *buffer, uint32_t size)
{
    uint8_t *out = buffer;

    if (block >= FS_BLOCKS || offset + size > FS_BLOCK || !store_start()) {
        return false;
    }
    while (size > 0) {
        const uint32_t pos = block * FS_BLOCK + offset;
        const uint32_t in = pos % SECTOR;
        const uint32_t n = size < SECTOR - in ? size : SECTOR - in;
        if (!fs_load(STORE_FS + pos / SECTOR)) {
            return false;
        }
        memcpy(out, fs_sector + in, n);
        out += n;
        offset += n;
        size -= n;
    }
    return true;
}

bool port_fs_program(uint32_t block, uint32_t offset, const void *data, uint32_t size)
{
    const uint8_t *in_data = data;

    if (block >= FS_BLOCKS || offset + size > FS_BLOCK || !store_start()) {
        return false;
    }
    while (size > 0) {
        const uint32_t pos = block * FS_BLOCK + offset;
        const uint32_t in = pos % SECTOR;
        const uint32_t n = size < SECTOR - in ? size : SECTOR - in;
        const uint32_t lba = STORE_FS + pos / SECTOR;
        if (!fs_load(lba)) {
            return false;
        }
        memcpy(fs_sector + in, in_data, n);
        if (!emmc_write(lba, fs_sector, 1)) {
            fs_sector_lba = 0xFFFFFFFFU;
            return false;
        }
        in_data += n;
        offset += n;
        size -= n;
    }
    return true;
}

bool port_fs_erase(uint32_t block)
{
    if (block >= FS_BLOCKS || !store_start()) {
        return false;
    }
    fs_sector_lba = 0xFFFFFFFFU;
    return fill_blank(STORE_FS + block * (FS_BLOCK / SECTOR), FS_BLOCK / SECTOR);
}
