/* Host test: Pod files, their limits, and power cuts during changes.
 * gcc -std=c11 -DLFS_NO_MALLOC -DLFS_NO_DEBUG -DLFS_NO_WARN -DLFS_NO_ERROR -Ikernel/include
 *     -Ikernel/services/storage -Ithird_party/littlefs tests/test_files.c
 *     kernel/services/storage/files.c third_party/littlefs/lfs.c third_party/littlefs/lfs_util.c
 *     -o test && ./test */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "files.h"

#define BLOCK 8192U
#define BLOCKS 64U

static uint8_t flash[BLOCKS][BLOCK];
static long budget = -1; /* programs and erases left before the power goes; -1: no limit */

void port_log(const char *line) { (void)line; }
uint32_t port_fs_blocks(uint32_t *size) { *size = BLOCK; return BLOCKS; }

bool port_fs_read(uint32_t block, uint32_t off, void *buffer, uint32_t size)
{
    assert(block < BLOCKS && off + size <= BLOCK);
    memcpy(buffer, &flash[block][off], size);
    return true;
}

bool port_fs_program(uint32_t block, uint32_t off, const void *data, uint32_t size)
{
    assert(block < BLOCKS && off + size <= BLOCK && off % 2U == 0 && size % 2U == 0);
    if (budget == 0) {
        return false;
    }
    if (budget > 0 && --budget == 0) {
        size /= 2U; /* cut off half way */
    }
    for (uint32_t i = 0; i < size; i++) {
        flash[block][off + i] &= ((const uint8_t *)data)[i]; /* flash only clears bits */
    }
    return budget != 0;
}

bool port_fs_erase(uint32_t block)
{
    assert(block < BLOCKS);
    if (budget == 0) {
        return false;
    }
    if (budget > 0 && --budget == 0) {
        memset(flash[block], 0xFF, BLOCK / 2U);
        return false;
    }
    memset(flash[block], 0xFF, BLOCK);
    return true;
}

static void restart(void)
{
    budget = -1;
    files_reset();
}

static void basics(void)
{
    char buffer[64], name[32];

    memset(flash, 0xFF, sizeof flash);
    restart();
    assert(files_read("Notes", "a", 0, buffer, sizeof buffer) == FILES_ERR_MISSING);
    assert(files_save("Notes", "a.txt", "hello", 5) == 5);
    assert(files_write("Notes", "a.txt", 5, " world", 6) == 6);
    assert(files_size("Notes", "a.txt") == 11);
    assert(files_read("Notes", "a.txt", 6, buffer, sizeof buffer) == 5);
    assert(memcmp(buffer, "world", 5) == 0);
    assert(files_read("Notes", "a.txt", 100, buffer, sizeof buffer) == 0);
    assert(files_list("Notes", 0, name) == 5 && strcmp(name, "a.txt") == 0);
    assert(files_list("Notes", 1, name) == FILES_ERR_MISSING);
    const int32_t room = files_room();
    assert(room > 0 && room < (int32_t)(BLOCKS * BLOCK));

    /* A Pod sees only its own folder, and no name leads out of it. */
    assert(files_size("Other", "a.txt") == FILES_ERR_MISSING);
    assert(files_size("..", "Notes") == FILES_ERR_MISSING);
    assert(files_save("Notes", "..", "x", 1) == FILES_ERR_NAME);
    assert(files_save("Notes", "../a", "x", 1) == FILES_ERR_NAME);
    assert(files_save("Notes", "", "x", 1) == FILES_ERR_NAME);

    /* No share per Pod: one may take all that is free, and no more. */
    static char big[BLOCK];
    uint32_t stored = 0;
    int32_t wrote;
    while ((wrote = files_write("Notes", "big", stored, big, sizeof big)) == (int32_t)sizeof big) {
        stored += sizeof big;
    }
    assert(wrote == FILES_ERR_FULL && stored > BLOCKS * BLOCK / 2U);
    assert(files_size("Notes", "big") == (int32_t)stored);
    assert(files_read("Notes", "a.txt", 0, buffer, sizeof buffer) == 11);
    assert(files_remove("Notes", "big") == 0 && files_room() > room / 2);

    assert(files_write("Notes", "big", BLOCKS * BLOCK, "x", 1) == FILES_ERR_FULL);
    assert(files_write("Notes", "big", 0xFFFFFFFFU, "x", 1) == FILES_ERR_FULL);

    restart(); /* it is all still there */
    assert(files_size("Notes", "a.txt") == 11);
    assert(files_remove("Notes", "a.txt") == 0);
    assert(files_size("Notes", "a.txt") == FILES_ERR_MISSING);
}

static void other_data_is_kept(void)
{
    memset(flash, 0xFF, sizeof flash);
    memset(flash[5], 0x12, BLOCK);
    restart();
    assert(files_save("Notes", "a", "x", 1) == FILES_ERR_NONE);
    assert(flash[5][0] == 0x12 && flash[0][0] == 0xFF);
}

/* Cuts the power at every step of a rewrite: the file is the old or the new one, never a mix. */
static void power_cuts(void)
{
    static char old_data[3000], new_data[3000], back[3000];
    static uint8_t start[BLOCKS][BLOCK];
    int old_seen = 0, new_seen = 0;

    memset(old_data, 'o', sizeof old_data);
    memset(new_data, 'n', sizeof new_data);
    memset(flash, 0xFF, sizeof flash);
    restart();
    assert(files_save("Game", "save", old_data, sizeof old_data) == (int32_t)sizeof old_data);
    memcpy(start, flash, sizeof flash);

    for (long cut = 1;; cut++) {
        memcpy(flash, start, sizeof flash);
        restart();
        budget = cut;
        const int32_t result = files_save("Game", "save", new_data, sizeof new_data);
        const bool finished = budget > 0;
        restart();
        assert(files_read("Game", "save", 0, back, sizeof back) == (int32_t)sizeof back);
        if (memcmp(back, old_data, sizeof back) == 0) {
            old_seen++;
            assert(result != (int32_t)sizeof new_data);
        } else {
            assert(memcmp(back, new_data, sizeof back) == 0);
            new_seen++;
        }
        /* and the file system still works */
        assert(files_save("Game", "after", "ok", 2) == 2);
        if (finished) {
            break;
        }
    }
    assert(old_seen > 0 && new_seen > 0);
    printf("power cut at %d points: %d old, %d new\n", old_seen + new_seen, old_seen, new_seen);

    /* A format that was cut off is done again. */
    memset(flash, 0xFF, sizeof flash);
    restart();
    budget = 2;
    (void)files_save("Game", "save", "x", 1);
    restart();
    assert(files_save("Game", "save", "x", 1) == 1);
}

static void logs(void)
{
    memset(flash, 0xFF, sizeof flash);
    restart();
    files_log("started");
    files_log("stopped");
    restart();
    uint32_t used = 0, total = 0;
    assert(files_size("x", "y") == FILES_ERR_MISSING); /* mounts */
    assert(files_usage(&used, &total) && used > 0 && total == BLOCKS * BLOCK);
    for (int i = 0; i < 3000; i++) { /* turns over to log.old without filling the area */
        files_log("a line that is long enough to make the log grow quickly");
    }
    assert(files_usage(&used, &total) && used < total / 2U);
}

int main(void)
{
    logs();
    basics();
    other_data_is_kept();
    power_cuts();
    puts("test_files: ok");
    return 0;
}
