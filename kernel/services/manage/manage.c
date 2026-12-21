/* A file is loaded into memory and checked completely before the flash is touched. A Pod takes
 * as many flash blocks as it needs and is moved (relocated) to where there is room. "Repair places"
 * moves the Pods towards the start of the flash when the owner asks, so that the free blocks join. */
#include "manage.h"

#include <stdio.h>
#include <string.h>

#include "fat.h"
#include "graphics.h"
#include "embrin/pod.h"
#include "embrin/port.h"
#include "pod_image.h"
#include "pod_stream.h"
#include "sign.h"

#define BAR_H 48
#define ROW_TOP 58
#define ROW_H 56
#define DRAG_MIN 12 /* a finger that moves further than this scrolls instead of tapping */
#define BUTTON_Y 410
#define BUTTON_H 56
#define DEPTH 8
#define NONE 0xFFFFFFFFU
#define MAX_BLOCKS 1024U /* flash blocks of the Pod area */
#define MAX_ITEMS 500U /* items of one folder that are looked at */
#define MAX_PLACES 64U /* Pods listed for removal */
#define MAX_SHOWN 128 /* folders and files listed in one folder */

#define PAPER GFX_RGB(236, 236, 240)
#define CARD  GFX_RGB(255, 255, 255)
#define INK   GFX_RGB(24, 24, 24)
#define GREY  GFX_RGB(110, 110, 116)
#define WHITE GFX_RGB(255, 255, 255)
#define BLUE  GFX_RGB(10, 132, 255)
#define RED   GFX_RGB(215, 50, 40)

typedef enum {
    MENU, REMOVE_LIST, REMOVE_ASK, SOURCES, BROWSE, INSTALL_ASK, MESSAGE, ERASE_ASK, ERASE_SURE, REPAIR_ASK
} screen_t;

static screen_t screen, after; /* "after" follows a message */
static bool dirty;
/* How far each list is scrolled, in pixels. */
static int remove_scroll, browse_scroll;
/* The finger on a list: where it went down, whether it has moved, and the speed it left. */
static struct {
    bool down, tracking, dragged;
    int x, y, last, speed;
} finger;

static uint32_t places[MAX_PLACES], place_count;
static bool free_block[MAX_BLOCKS];       /* blank and not kept by any Pod */
static uint32_t free_bytes, largest_free; /* room left, and the largest app that fits */
static uint32_t chosen; /* first block to erase or write */
static uint32_t previous; /* block of an older copy to remove after installing, or NONE */

static fat_t fat;
static uint32_t media;
static uint32_t folder[DEPTH];
static int depth;
static fat_entry_t shown[MAX_SHOWN];
static int shown_count;

static uint32_t image_size;  /* bytes to be written */
static uint32_t staged_size; /* bytes of the file in the staging area */

/* A file larger than the staging area is not loaded: it is read from the drive in pieces, three
 * times (to check it, to find its checksum once moved, and to write it). The staging area then
 * holds only its address table, and the pieces. */
#define BIG_TABLE_MAX (1024U * 1024U)
#define BIG_CHUNK (256U * 1024U)
static bool big;               /* the file waiting to be installed is read in pieces */
static fat_entry_t big_file;
static fat_file_t big_cursor;
static kpod_scan_t big_scan;
static uint32_t big_target;    /* address the Pod will be moved to */
static const char *big_text;   /* what is being done, for the screen */
static uint32_t big_shown;     /* megabytes shown so far */

#define MOVES_MAX 64U
typedef struct {
    uint32_t from, to; /* blocks */
} move_t;
static move_t moves[MOVES_MAX];
static uint32_t move_count;
static char line1[96], line2[96];

/* ---- Pods in flash ---- */

/* The name of the Pod in a place, or false if it holds none. */
static bool pod_name(uint32_t index, char *name)
{
    uint32_t room;
    const uint8_t *image = port_pod_store(index, &room);
    kpod_header_t h;

    if (image == NULL) {
        return false;
    }
    memcpy(&h, image, sizeof h);
    if (h.magic != KPOD_MAGIC) {
        return false;
    }
    h.name[KPOD_NAME_LEN - 1] = '\0';
    memcpy(name, h.name, KPOD_NAME_LEN);
    return true;
}

static uint32_t block_size(void)
{
    uint32_t block = 0;
    (void)port_pod_store(port_pod_store_count() - 1U, &block);
    return block;
}

/* Blocks kept for the Pod starting at "index", or 0 if none starts there. */
static uint32_t pod_blocks(uint32_t index)
{
    uint32_t room;
    const uint8_t *image = port_pod_store(index, &room);
    kpod_header_t h;

    memcpy(&h, image, sizeof h);
    if (h.magic != KPOD_MAGIC) {
        return 0;
    }
    if (h.flash_addr != (uint32_t)(uintptr_t)image || h.image_size < sizeof h ||
        h.image_size > room) {
        return 1; /* damaged: it can still be removed */
    }
    return kpod_span(kpod_stored_size(image, room), block_size()) / block_size();
}

static void find_pods(void)
{
    place_count = 0;
    for (uint32_t i = 0; i < port_pod_store_count() && place_count < MAX_PLACES;) {
        const uint32_t blocks = pod_blocks(i);
        if (blocks != 0) {
            places[place_count++] = i;
        }
        i += blocks != 0 ? blocks : 1U;
    }
}

/* ---- Free space ---- */

static bool blank(uint32_t index)
{
    uint32_t room;
    const uint32_t *word = (const uint32_t *)(const void *)port_pod_store(index, &room);

    for (uint32_t i = 0; i < block_size() / 4U; i++) {
        if (word[i] != 0xFFFFFFFFU) {
            return false;
        }
    }
    return true;
}

/* True if an image of this size may start at block "index": well placed, and on free blocks or
 * those of the Pod at "own", which it replaces. Needs find_room() first. */
static bool fits(uint32_t index, uint32_t size, uint32_t own)
{
    const uint32_t block = block_size(), count = port_pod_store_count();
    const uint32_t blocks = kpod_span(size, block) / block;
    const uint32_t own_blocks = own != NONE ? pod_blocks(own) : 0U;

    if (size > count * block || index + blocks > count) {
        return false;
    }
    for (uint32_t i = index; i < index + blocks; i++) {
        const bool mine = own != NONE && i >= own && i < own + own_blocks;
        if (!mine && !free_block[i]) {
            return false;
        }
    }
    return true;
}

/* Maps the free blocks and works out how much room there is for more apps. */
static void find_room(void)
{
    const uint32_t block = block_size();
    const uint32_t count = port_pod_store_count() < MAX_BLOCKS ? port_pod_store_count() : MAX_BLOCKS;
    uint32_t free_count = 0;

    for (uint32_t i = 0; i < count;) {
        const uint32_t n = pod_blocks(i);
        if (n == 0) {
            free_block[i] = blank(i);
            free_count += free_block[i] ? 1U : 0U;
            i++;
            continue;
        }
        for (uint32_t end = i + n; i < end && i < count; i++) {
            free_block[i] = false;
        }
    }
    free_bytes = free_count * block;
    largest_free = 0;
    for (uint32_t i = 0, run = 0; i < count; i++) {
        run = free_block[i] ? run + 1U : 0U;
        largest_free = run * block > largest_free ? run * block : largest_free;
    }
    char line[96];
    snprintf(line, sizeof line, "Menu: %lu KB free for apps, largest that fits %lu KB",
             (unsigned long)(free_bytes / 1024U), (unsigned long)(largest_free / 1024U));
    port_log(line);
}

/* "9.5 MB" or "640 KB". */
static void size_text(char *out, size_t room, uint32_t bytes)
{
    const uint32_t mb = 1024U * 1024U;
    if (bytes >= mb) {
        const uint32_t tenths = (uint32_t)((uint64_t)bytes * 10U / mb);
        snprintf(out, room, "%lu.%lu MB", (unsigned long)(tenths / 10U), (unsigned long)(tenths % 10U));
    } else {
        snprintf(out, room, "%lu KB", (unsigned long)(bytes / 1024U));
    }
}

/* The block of the installed Pod with this name, or NONE. */
static uint32_t installed_as(const char *wanted)
{
    char name[KPOD_NAME_LEN];

    find_pods();
    for (uint32_t i = 0; i < place_count; i++) {
        if (pod_name(places[i], name) && strcmp(name, wanted) == 0) {
            return places[i];
        }
    }
    return NONE;
}

/* ---- Files ---- */

static bool read_sector(void *ctx, uint32_t sector, uint8_t *buffer)
{
    (void)ctx;
    return port_media_read(media, sector, buffer);
}

/* Several sectors at once, which is much faster from a USB drive; if that fails, one by one. */
static bool read_sectors(void *ctx, uint32_t sector, uint8_t *buffer, uint32_t count)
{
    (void)ctx;
    if (port_media_read_many(media, sector, buffer, count)) {
        return true;
    }
    port_log("Menu: reading several sectors failed, trying one by one");
    for (uint32_t i = 0; i < count; i++) {
        if (!port_media_read(media, sector + i, buffer + i * FAT_SECTOR)) {
            return false;
        }
    }
    return true;
}

static bool is_kpod(const char *name)
{
    const size_t n = strlen(name);
    if (n < 5 || name[n - 5] != '.') {
        return false;
    }
    for (int i = 0; i < 4; i++) {
        if ((name[n - 4 + i] | 0x20) != "kpod"[i]) {
            return false;
        }
    }
    return true;
}

/* Reads the folders and .kpod files of the current folder. */
static void list_folder(void)
{
    fat_entry_t entry;

    shown_count = 0;
    for (uint32_t i = 0; i < MAX_ITEMS && shown_count < MAX_SHOWN &&
                         fat_entry(&fat, folder[depth], i, &entry); i++) {
        if (!entry.is_dir && !is_kpod(entry.name)) {
            continue;
        }
        shown[shown_count++] = entry;
    }
}

static void draw(void);

/* ---- Making room: moving installed Pods so that the free blocks come together ---- */

/* Bytes of the Pod at "index" if it can be moved to another place, else 0. It needs its
 * address table, which tells what to change, and must fit the buffer it passes through. */
static uint32_t movable_size(uint32_t index, uint32_t buffer)
{
    uint32_t room;
    const uint8_t *image = port_pod_store(index, &room);
    kpod_header_t h;

    memcpy(&h, image, sizeof h);
    if (h.magic != KPOD_MAGIC || h.flash_addr != (uint32_t)(uintptr_t)image ||
        h.image_size < sizeof h || h.image_size > room) {
        return 0;
    }
    const uint32_t size = kpod_stored_size(image, room);
    return size > h.image_size && size <= buffer ? size : 0U;
}

/* The moves that free "need" blocks starting at "window", with each destination free and apart
 * from what is moved, so that a Pod is always whole somewhere. Returns the blocks to be moved,
 * or NONE if it cannot be done there. Needs find_pods() and find_room() first. */
static uint32_t plan_window(uint32_t window, uint32_t need, uint32_t buffer, move_t *list,
                            uint32_t *count)
{
    static bool empty[MAX_BLOCKS], own[MAX_BLOCKS], done[MAX_PLACES];
    const uint32_t blocks = port_pod_store_count();
    uint32_t cost = 0;

    memcpy(empty, free_block, sizeof empty);
    memset(own, 0, sizeof own);
    memset(done, 0, sizeof done);
    for (uint32_t p = 0; p < place_count; p++) {
        for (uint32_t i = places[p], n = pod_blocks(i); n > 0 && i < blocks; i++, n--) {
            own[i] = true;
        }
    }
    for (uint32_t i = window; i < window + need; i++) {
        if (!free_block[i] && !own[i]) {
            return NONE; /* something that is not a Pod is here */
        }
    }
    *count = 0;
    for (;;) {
        uint32_t next = NONE, length = 0; /* the largest Pod still in the window */
        for (uint32_t p = 0; p < place_count; p++) {
            const uint32_t n = pod_blocks(places[p]);
            if (!done[p] && places[p] < window + need && places[p] + n > window && n > length) {
                next = p;
                length = n;
            }
        }
        if (next == NONE) {
            return cost;
        }
        const uint32_t from = places[next];
        uint32_t to = NONE;
        for (uint32_t i = 0, run = 0; i < blocks && to == NONE; i++) {
            const bool outside = i < window || i >= window + need;
            run = empty[i] && outside ? run + 1U : 0U;
            to = run == length ? i + 1U - length : NONE;
        }
        if (to == NONE || *count == MOVES_MAX || movable_size(from, buffer) == 0) {
            return NONE;
        }
        for (uint32_t i = 0; i < length; i++) {
            empty[to + i] = false;
            empty[from + i] = true;
        }
        list[(*count)++] = (move_t){from, to};
        done[next] = true;
        cost += length;
    }
}

/* Chooses the place for "need" blocks that takes the least moving; NONE if there is none. */
static uint32_t plan_room(uint32_t need, uint32_t buffer)
{
    move_t list[MOVES_MAX];
    uint32_t best = NONE, best_cost = NONE, count = 0;
    const uint32_t blocks = port_pod_store_count();

    move_count = 0;
    if (need == 0 || need > free_bytes / block_size()) {
        return NONE;
    }
    for (uint32_t window = 0; window + need <= blocks; window++) {
        const uint32_t cost = plan_window(window, need, buffer, list, &count);
        if (cost < best_cost) {
            best = window;
            best_cost = cost;
            move_count = count;
            memcpy(moves, list, count * sizeof list[0]);
        }
    }
    return best;
}

/* Copies a Pod to free blocks, and only when that copy has been checked erases the old one. */
static bool move_pod(const move_t *move, uint8_t *buffer, uint32_t buffer_size)
{
    uint32_t room, ram_size;
    uint8_t *ram;
    const uint8_t *from = port_pod_store(move->from, &room);
    const uint32_t size = movable_size(move->from, buffer_size);
    const uint8_t *to = port_pod_store(move->to, &room);

    if (size == 0 || size > room) {
        return false;
    }
    memcpy(buffer, from, size);
    if (kpod_relocate(buffer, size, (uint32_t)(uintptr_t)to) != NULL) {
        return false;
    }
    port_pod_memory(&ram, &ram_size);
    const kpod_limits_t limits = {(uint32_t)(uintptr_t)to, room, (uint32_t)(uintptr_t)ram, ram_size,
                                  port_pod_arch(), block_size(), move->to * block_size()};
    return kpod_check(buffer, &limits) == NULL && port_pod_store_write(move->to, buffer, size) &&
           port_pod_store_erase(move->from);
}

/* ---- Repair places: Pods move down into free blocks so that the free blocks come together ---- */

static uint32_t repair_before, repair_after; /* the largest app that fits, now and after */
static uint32_t repair_stuck;                /* Pods that cannot be moved (no address table) */

/* The largest run of free blocks, in bytes. */
static uint32_t largest_run(const bool *empty, uint32_t count)
{
    uint32_t best = 0;

    for (uint32_t i = 0, run = 0; i < count; i++) {
        run = empty[i] ? run + 1U : 0U;
        best = run > best ? run : best;
    }
    return best * block_size();
}

/* Works out the moves, each into the lowest free blocks below the Pod, until none helps. A Pod
 * may move more than once; every move goes to blocks that are free at that moment. Needs
 * find_pods() and find_room() first. Returns the number of moves, kept in "moves". */
static uint32_t plan_repair(uint32_t buffer)
{
    static bool empty[MAX_BLOCKS], can[MAX_PLACES];
    static uint32_t at[MAX_PLACES], length[MAX_PLACES];
    const uint32_t blocks = port_pod_store_count() < MAX_BLOCKS ? port_pod_store_count() : MAX_BLOCKS;

    memcpy(empty, free_block, sizeof empty);
    repair_stuck = 0;
    for (uint32_t p = 0; p < place_count; p++) {
        at[p] = places[p];
        length[p] = pod_blocks(places[p]);
        can[p] = movable_size(places[p], buffer) != 0;
        repair_stuck += can[p] ? 0U : 1U;
    }
    repair_before = largest_run(empty, blocks);
    move_count = 0;
    for (bool moved = true; moved && move_count < MOVES_MAX;) {
        moved = false;
        for (uint32_t p = 0; p < place_count && move_count < MOVES_MAX; p++) {
            uint32_t to = NONE;
            for (uint32_t i = 0, run = 0; can[p] && i < at[p] && to == NONE; i++) {
                run = empty[i] ? run + 1U : 0U;
                to = run == length[p] ? i + 1U - length[p] : NONE;
            }
            if (to == NONE || to + length[p] > at[p]) {
                continue;
            }
            for (uint32_t i = 0; i < length[p]; i++) {
                empty[to + i] = false;
                empty[at[p] + i] = true;
            }
            moves[move_count++] = (move_t){at[p], to};
            at[p] = to;
            moved = true;
        }
    }
    repair_after = largest_run(empty, blocks);
    return move_count;
}

/* The part of the staging area after the new file, through which Pods are moved. */
static uint8_t *move_buffer(uint32_t *size)
{
    uint8_t *stage;
    uint32_t stage_size;

    port_staging(&stage, &stage_size);
    const uint32_t used = (staged_size + 15U) & ~15U;
    *size = used < stage_size ? stage_size - used : 0U;
    return stage + used;
}

/* ---- Actions ---- */

static void show(screen_t next)
{
    screen = next;
    finger.speed = 0;
    dirty = true;
    if (next == MENU) {
        find_room();
    }
}

static void message(const char *first, const char *second, screen_t then)
{
    snprintf(line1, sizeof line1, "%s", first);
    snprintf(line2, sizeof line2, "%s", second);
    after = then;
    show(MESSAGE);
}

static void open_source(uint32_t index)
{
    media = index;
    const char *error = port_media_open(index);
    if (error != NULL) {
        message(port_media_name(index), error, SOURCES);
        return;
    }
    if (!fat_mount(&fat, read_sector, NULL)) {
        message(port_media_name(index), "Not readable: it must be formatted as FAT32", SOURCES);
        return;
    }
    fat.read_many = read_sectors;
    depth = 0;
    folder[0] = FAT_ROOT;
    browse_scroll = 0;
    show(BROWSE);
    list_folder();
}

/* Finds the place for a Pod of "stored" bytes: where it was, where it was linked, or the first gap,
 * if need be after moving others. Sets "previous", the planned moves and "staged_size"; on
 * success returns true and the place in *index, else tells the user why not. */
static bool pick_place(const char *file_name, const kpod_header_t *header, uint32_t stored,
                       uint32_t staged, uint32_t *place)
{
    uint32_t room = 0;
    kpod_header_t h = *header;
    const uint8_t *base = port_pod_store(0, &room);
    const uint32_t block = block_size(), count = port_pod_store_count();
    const uint32_t linked = (h.flash_addr - (uint32_t)(uintptr_t)base) / block;

    h.name[KPOD_NAME_LEN - 1] = '\0';
    previous = installed_as(h.name);
    find_room();
    uint32_t index = NONE;
    staged_size = staged;
    move_count = 0;
    if (previous != NONE && fits(previous, stored, previous)) {
        index = previous; /* replace the older copy where it is */
    } else if (linked < count && fits(linked, stored, NONE)) {
        index = linked;
    } else {
        for (uint32_t i = 0; i < count && index == NONE; i++) {
            index = fits(i, stored, NONE) ? i : NONE;
        }
    }
    if (index == NONE) { /* no gap is large enough: perhaps they are together */
        uint32_t buffer_size;
        (void)move_buffer(&buffer_size);
        index = plan_room(kpod_span(stored, block) / block, buffer_size);
    }
    if (index == NONE) {
        char amount[16], why[64];
        size_text(amount, sizeof amount, free_bytes);
        snprintf(why, sizeof why, "Not enough room: %s free. Remove an app.", amount);
        message(file_name, why, BROWSE);
        return false;
    }
    *place = index;
    return true;
}

/* Asks whether to install the Pod that was checked and given a place. */
static void ask_install(const char *name, uint32_t image_bytes)
{
    snprintf(line1, sizeof line1, "Install %.31s?", name);
    snprintf(line2, sizeof line2, "%lu KB.%s%s", (unsigned long)(image_bytes + 1023U) / 1024U,
             previous != NONE ? " It replaces the installed one." : "",
             move_count != 0 ? " Apps will be moved to make room." : "");
    show(INSTALL_ASK);
}

/* Reads the big file for kpod_verify_stream and the writing pass, with a count on the screen. */
static bool big_read(void *ctx, uint32_t pos, uint8_t *buf, uint32_t len)
{
    (void)ctx;
    if (pos == 0) {
        fat_file_open(&big_cursor, &big_file);
        big_shown = 0;
    }
    if (big_text != NULL && pos >> 22 != big_shown && pos < big_file.size - KPOD_SIGN_BYTES) { /* every 4 MB */
        char text[48];
        big_shown = pos >> 22;
        snprintf(text, sizeof text, "%s %lu of %lu MB", big_text, (unsigned long)(pos >> 20),
                 (unsigned long)(big_file.size >> 20));
        message("Reading, do not remove the drive", text, BROWSE);
        draw();
    }
    big_cursor.position = pos;
    const int32_t got = fat_file_read(&fat, &big_cursor, buf, len);
    if (got != (int32_t)len) {
        char log[80];
        snprintf(log, sizeof log, "Menu: big file read failed at %lu of %lu, wanted %lu, got %ld",
                 (unsigned long)pos, (unsigned long)big_file.size, (unsigned long)len, (long)got);
        port_log(log);
    }
    return got == (int32_t)len;
}

/* Like open_file, for a file that does not fit the staging area. */
static void open_big(const fat_entry_t *file)
{
    uint8_t *stage, *ram;
    uint32_t stage_size, ram_size, room = 0, signed_size = 0, index = NONE;

    port_staging(&stage, &stage_size);
    if (stage_size < BIG_TABLE_MAX + BIG_CHUNK + 4096U) {
        message(file->name, "The file is too large", BROWSE);
        return;
    }
    big_file = *file;
    fat_file_open(&big_cursor, &big_file);
    kpod_scan_begin(&big_scan, stage, BIG_TABLE_MAX);
    big_text = "Checking";
    const char *error = kpod_verify_stream(big_read, NULL, file->size, stage + BIG_TABLE_MAX, BIG_CHUNK,
                                           kpod_scan_observe, &big_scan, &signed_size);
    if (error != NULL) {
        port_log("Menu: big file refused:");
        port_log(error);
        message(file->name, error, BROWSE);
        return;
    }
    error = kpod_scan_end(&big_scan, signed_size);
    if (error != NULL) {
        message(file->name, error, BROWSE);
        return;
    }
    kpod_header_t h = big_scan.h;
    port_pod_memory(&ram, &ram_size);
    (void)port_pod_store(0, &room);
    kpod_limits_t limits = {h.flash_addr, room, (uint32_t)(uintptr_t)ram, ram_size,
                            port_pod_arch(), 0, 0};
    error = kpod_check_header(&h, &limits);
    if (error != NULL) {
        message(file->name, error, BROWSE);
        return;
    }
    if (!pick_place(file->name, &h, big_scan.stored, BIG_TABLE_MAX, &index)) {
        return;
    }
    const uint32_t block = block_size();
    const uint8_t *target = port_pod_store(index, &room);
    big_target = (uint32_t)(uintptr_t)target;
    if (big_target != h.flash_addr) {
        error = big_scan.reloc_count == 0 ? "built for one place only" : NULL;
        h.flash_addr = big_target;
    }
    if (error == NULL) {
        limits = (kpod_limits_t){big_target, room, (uint32_t)(uintptr_t)ram, ram_size,
                                 port_pod_arch(), block, index * block};
        error = kpod_check_header(&h, &limits);
    }
    if (error != NULL) {
        message(file->name, error, BROWSE);
        return;
    }
    big = true;
    chosen = index;
    image_size = big_scan.stored;
    ask_install(h.name, h.image_size);
}

/* Loads the file, checks it, finds room and moves it there; nothing is written yet. */
static void open_file(const fat_entry_t *file)
{
    uint8_t *stage, *ram;
    uint32_t stage_size, ram_size, room = 0;
    kpod_header_t h;

    big = false;
    message("Reading...", file->name, BROWSE);
    draw();
    port_staging(&stage, &stage_size);
    if (file->size > stage_size) {
        open_big(file);
        return;
    }
    if (file->size < sizeof h || !fat_load(&fat, file, stage, stage_size)) {
        message(file->name, "The file cannot be read", BROWSE);
        return;
    }
    memcpy(&h, stage, sizeof h);
    if (h.magic != KPOD_MAGIC) {
        message(file->name, "Not a Pod", BROWSE);
        return;
    }
    /* Nothing else about the file is trusted until the signature has been checked (POD-05). */
    uint32_t file_size = 0;
    const char *error = kpod_verify(stage, file->size, &file_size);
    if (error != NULL) {
        port_log("Menu: file refused, bad or missing signature");
        message(file->name, error, BROWSE);
        return;
    }
    port_pod_memory(&ram, &ram_size);
    (void)port_pod_store(0, &room);
    /* First as it was built: this checks the whole file. The checksum covers image_size
     * bytes, so the file must hold them all. */
    kpod_limits_t limits = {h.flash_addr, room, (uint32_t)(uintptr_t)ram, ram_size,
                            port_pod_arch(), 0, 0};
    error = h.image_size > file_size ? "the file is cut short" : kpod_check(stage, &limits);
    if (error != NULL) {
        message(file->name, error, BROWSE);
        return;
    }

    const uint32_t block = block_size();
    /* With its address table, which is kept too so that the Pod can be moved later. */
    const uint32_t stored = kpod_stored_size(stage, file_size);
    uint32_t index = NONE;
    if (!pick_place(file->name, &h, stored, file_size, &index)) {
        return;
    }
    const uint8_t *target = port_pod_store(index, &room);
    if ((uint32_t)(uintptr_t)target != h.flash_addr) {
        error = kpod_relocate(stage, file_size, (uint32_t)(uintptr_t)target);
    }
    if (error == NULL) {
        limits = (kpod_limits_t){(uint32_t)(uintptr_t)target, room, (uint32_t)(uintptr_t)ram,
                                 ram_size, port_pod_arch(), block, index * block};
        error = kpod_check(stage, &limits);
    }
    if (error != NULL) {
        message(file->name, error, BROWSE);
        return;
    }
    chosen = index;
    image_size = stored;
    h.name[KPOD_NAME_LEN - 1] = '\0';
    ask_install(h.name, h.image_size);
}

/* Writes the pieces of the big file, as kpod_stream_write gives them. */
static bool big_write(void *ctx, uint32_t pos, const uint8_t *data, uint32_t len)
{
    (void)ctx;
    if (pos == 0) {
        big_text = NULL; /* the checking is done: from here only this shows progress */
        if (!port_pod_store_begin(chosen, image_size)) {
            port_log("Menu: the place could not be erased for the big Pod");
            return false;
        }
        port_log("Menu: place erased, writing the big Pod");
    }
    if (pos >> 22 != big_shown) { /* every 4 MB */
        char text[48];
        big_shown = pos >> 22;
        snprintf(text, sizeof text, "%lu of %lu MB. Do not switch off.", (unsigned long)(pos >> 20),
                 (unsigned long)(image_size >> 20));
        message("Installing...", text, MENU);
        draw();
    }
    if (!port_pod_store_append(chosen, pos, data, len)) {
        char log[64];
        snprintf(log, sizeof log, "Menu: writing failed at byte %lu", (unsigned long)pos);
        port_log(log);
        return false;
    }
    return true;
}

/* Moves the big Pod where it was chosen to go, reading it from the drive again. */
static bool big_install(void)
{
    uint8_t *stage;
    uint32_t stage_size;

    port_staging(&stage, &stage_size);
    big_text = "Preparing";
    big_shown = 0;
    fat_file_open(&big_cursor, &big_file);
    const char *error = kpod_stream_write(&big_scan, big_target, big_read, NULL, big_write, NULL,
                                          stage + BIG_TABLE_MAX, BIG_CHUNK);
    if (error != NULL) {
        port_log("Menu: big install failed");
        port_pod_store_abort(chosen, image_size); /* blank blocks, not half a Pod */
        return false;
    }
    return true;
}

static void install(void)
{
    uint8_t *stage;
    uint32_t stage_size;
    char name[KPOD_NAME_LEN] = "";

    port_staging(&stage, &stage_size);
    for (uint32_t i = 0; i < move_count; i++) {
        uint32_t buffer_size;
        uint8_t *buffer = move_buffer(&buffer_size);
        (void)pod_name(moves[i].from, name);
        message("Making room, do not switch off", name, MENU);
        draw();
        if (!move_pod(&moves[i], buffer, buffer_size)) {
            port_log("Menu: an app could not be moved");
            message("Install failed", "An app could not be moved. Nothing is lost.", MENU);
            return;
        }
        port_log("Menu: Pod moved");
        previous = previous == moves[i].from ? moves[i].to : previous;
    }
    name[0] = '\0';
    message("Installing...", "Do not switch off.", MENU);
    draw();
    const bool ok = big ? big_install() : port_pod_store_write(chosen, stage, image_size);
    big = false;
    if (ok && previous != NONE && previous != chosen) {
        (void)port_pod_store_erase(previous); /* the older copy, only once the new one is in */
    }
    (void)pod_name(chosen, name);
    port_log(ok ? "Menu: Pod installed" : "Menu: install failed");
    message(ok ? name : "Install failed", ok ? "Installed." : "The flash place was not written.", MENU);
}

/* Looks at what a repair would do and asks first. */
static void ask_repair(void)
{
    uint32_t buffer_size;
    char before[16], after[16];

    staged_size = 0; /* no file is waiting: the whole staging area carries the Pods */
    find_pods();
    find_room();
    (void)move_buffer(&buffer_size);
    if (plan_repair(buffer_size) == 0) {
        snprintf(line2, sizeof line2, repair_stuck != 0 ? "%lu apps cannot be moved." : "Nothing to move.",
                 (unsigned long)repair_stuck);
        message("The Pod places are already together", line2, MENU);
        return;
    }
    size_text(before, sizeof before, repair_before);
    size_text(after, sizeof after, repair_after);
    snprintf(line1, sizeof line1, "Repair the Pod places?");
    snprintf(line2, sizeof line2, "%lu apps move down. Largest app that fits: %s, then %s.",
             (unsigned long)move_count, before, after);
    show(REPAIR_ASK);
}

/* Moves the Pods as planned; each one is copied, checked and only then erased where it was. */
static void repair(void)
{
    char name[KPOD_NAME_LEN] = "";
    uint32_t buffer_size;
    uint8_t *buffer = move_buffer(&buffer_size);

    port_log("Menu: repairing the Pod places");
    for (uint32_t i = 0; i < move_count; i++) {
        (void)pod_name(moves[i].from, name);
        snprintf(line2, sizeof line2, "%lu of %lu: %.31s", (unsigned long)(i + 1U),
                 (unsigned long)move_count, name);
        message("Repairing, do not switch off", line2, MENU);
        draw();
        if (!move_pod(&moves[i], buffer, buffer_size)) {
            port_log("Menu: repair stopped, an app could not be moved");
            message("Repair stopped", "An app could not be moved. Nothing is lost.", MENU);
            return;
        }
    }
    port_log("Menu: Pod places repaired");
    char after[16];
    size_text(after, sizeof after, repair_after);
    snprintf(line2, sizeof line2, "Largest app that fits now: %s.", after);
    message("Pod places repaired", line2, MENU);
}

static void remove_pod(void)
{
    char name[KPOD_NAME_LEN] = "";

    (void)pod_name(chosen, name);
    message("Removing...", "Do not switch off.", REMOVE_LIST);
    draw();
    const bool ok = port_pod_store_erase(chosen);
    port_log(ok ? "Menu: Pod removed" : "Menu: remove failed");
    message(ok ? name : "Remove failed", ok ? "Removed." : "The flash place was not erased.",
            REMOVE_LIST);
}

/* Erases the whole external flash: apps, files, settings and anything else on it. */
static void erase_all(void)
{
    const uint32_t count = port_flash_blocks();
    bool ok = count != 0;
    char progress[32];

    port_log("Menu: erasing all external flash");
    for (uint32_t i = 0; ok && i < count; i++) {
        if (i % 8U == 0) {
            snprintf(progress, sizeof progress, "%lu%% done", (unsigned long)(i * 100U / count));
            message("Erasing...", progress, MENU);
            draw();
        }
        ok = port_flash_erase_block(i);
    }
    find_pods();
    find_room();
    port_log(ok ? "Menu: external flash erased" : "Menu: erase failed");
    message(ok ? "Erased" : "Erase failed",
            ok ? "Restart the board, then install your apps." : "Try again.", MENU);
}

/* ---- Screens ---- */

static void text(int x, int y, const char *s, uint16_t color, int large)
{
    gfx_text(gfx_screen(), x, y, s, (int)strlen(s), color, large);
}

static void centred(int cx, int y, const char *s, uint16_t color, int large)
{
    text(cx - gfx_text_width(s, (int)strlen(s), large) / 2, y, s, color, large);
}

/* The part of the screen a list scrolls in. */
static gfx_rect_t list_area(void)
{
    const gfx_rect_t all = gfx_screen();
    return (gfx_rect_t){0, BAR_H, all.w, all.h - BAR_H};
}

static int *list_scroll(void)
{
    return screen == REMOVE_LIST ? &remove_scroll : &browse_scroll;
}

static int list_count(void)
{
    return screen == REMOVE_LIST ? (int)place_count : shown_count;
}

/* The furthest the list can move: the last row ends just above the bottom edge. */
static int list_end(void)
{
    const int end = ROW_TOP - BAR_H + list_count() * ROW_H + 8 - list_area().h;
    return end > 0 ? end : 0;
}

static void scroll_by(int pixels)
{
    int *scroll = list_scroll();
    int to = *scroll + pixels;

    if (to >= list_end() || to <= 0) {
        to = to <= 0 ? 0 : list_end();
        finger.speed = 0;
    }
    dirty = dirty || to != *scroll;
    *scroll = to;
}

static void row(int index, const char *label, const char *right, uint16_t right_color)
{
    const gfx_rect_t area = list_area();
    const bool list = screen == REMOVE_LIST || screen == BROWSE;
    const int y = ROW_TOP + index * ROW_H - (list ? *list_scroll() : 0);

    if (y + ROW_H <= area.y || y >= area.y + area.h) {
        return;
    }
    gfx_fill(area, (gfx_rect_t){16, y, area.w - 32, ROW_H - 4}, CARD);
    gfx_text(area, 32, y + 13, label, (int)strlen(label), INK, 1);
    gfx_text(area, area.w - 40 - gfx_text_width(right, (int)strlen(right), 0), y + 16, right,
             (int)strlen(right), right_color, 0);
}

/* A thin bar at the right shows where in a longer list the screen is. */
static void scroll_bar(void)
{
    const gfx_rect_t area = list_area();
    const int end = list_end();

    if (end == 0) {
        return;
    }
    const int length = area.h * area.h / (area.h + end);
    const int top = area.y + (area.h - length) * *list_scroll() / end;
    gfx_fill(area, (gfx_rect_t){area.w - 9, top + 2, 5, length - 4}, GREY);
}

static void button(int x, const char *label, uint16_t color)
{
    gfx_fill(gfx_screen(), (gfx_rect_t){x, BUTTON_Y, 240, BUTTON_H}, color);
    centred(x + 120, BUTTON_Y + 14, label, WHITE, 1);
}

static void draw(void)
{
    static const char *const titles[] = {"Menu", "Uninstall", "Uninstall", "Install from",
                                         "Choose a Pod", "Install", "Menu",
                                         "Erase all", "Erase all", "Repair places"};
    const gfx_rect_t all = gfx_screen();

    if (!dirty) {
        return;
    }
    dirty = false;
    gfx_fill(all, all, PAPER);
    gfx_fill(all, (gfx_rect_t){0, 0, all.w, BAR_H}, INK);
    centred(all.w / 2, 11, titles[screen], WHITE, 1);
    if (screen != MESSAGE) {
        text(20, 11, screen == MENU ? "Close" : "Back", BLUE, 1);
    }

    switch (screen) {
    case MENU:
        row(0, "Install", "from SD card or USB drive", GREY);
        row(1, "Uninstall", "remove an app", GREY);
        row(2, "Repair places", "gather free space", GREY);
        row(3, "Erase all", "apps, files and settings", RED);
        {
            char amount[16], whole[16], line[64];
            size_text(amount, sizeof amount, free_bytes);
            size_text(whole, sizeof whole, port_pod_store_count() * block_size());
            snprintf(line, sizeof line, "%s free of %s for apps", amount, whole);
            centred(all.w / 2, 306, line, INK, 1);
            size_text(amount, sizeof amount, largest_free);
            snprintf(line, sizeof line, "Largest app that fits now: %s", amount);
            centred(all.w / 2, 344, line, GREY, 0);
        }
        break;
    case REMOVE_LIST: {
        char name[KPOD_NAME_LEN];
        scroll_by(0); /* the list may have become shorter */
        for (int i = 0; i < (int)place_count; i++) {
            if (pod_name(places[i], name)) {
                row(i, name, "Remove", RED);
            }
        }
        scroll_bar();
        if (place_count == 0) {
            centred(all.w / 2, 200, "No apps installed", GREY, 1);
        }
        break;
    }
    case SOURCES:
        for (uint32_t i = 0; i < port_media_count(); i++) {
            row((int)i, port_media_name(i), "Open", BLUE);
        }
        break;
    case BROWSE:
        for (int i = 0; i < shown_count; i++) {
            row(i, shown[i].name, shown[i].is_dir ? "Folder" : "Pod", shown[i].is_dir ? GREY : BLUE);
        }
        scroll_bar();
        if (shown_count == 0) {
            centred(all.w / 2, 200, "No folders or .kpod files here", GREY, 1);
        }
        break;
    case REMOVE_ASK:
    case INSTALL_ASK:
        centred(all.w / 2, 160, line1, INK, 1);
        centred(all.w / 2, 210, line2, GREY, 0);
        button(130, "Cancel", GREY);
        button(430, screen == REMOVE_ASK ? "Remove" : "Install",
               screen == REMOVE_ASK ? RED : BLUE);
        break;
    case REPAIR_ASK:
        centred(all.w / 2, 140, line1, INK, 1);
        centred(all.w / 2, 190, line2, GREY, 0);
        centred(all.w / 2, 220, "Each app is copied and checked before the old copy is erased.", GREY, 0);
        button(130, "Cancel", GREY);
        button(430, "Repair", BLUE);
        break;
    case ERASE_ASK:
        centred(all.w / 2, 140, "Erase the whole external flash?", INK, 1);
        centred(all.w / 2, 200, "All apps, saved files, settings and any other data on it", GREY, 0);
        centred(all.w / 2, 230, "are removed. This cannot be undone.", GREY, 0);
        button(130, "Cancel", GREY);
        button(430, "Continue", RED);
        break;
    case ERASE_SURE: /* the buttons change sides, so that a double tap does not erase */
        centred(all.w / 2, 140, "Are you sure?", INK, 1);
        centred(all.w / 2, 200, "It takes several minutes. Do not switch off.", GREY, 0);
        button(130, "Erase all", RED);
        button(430, "Cancel", GREY);
        break;
    case MESSAGE:
        centred(all.w / 2, 160, line1, INK, 1);
        centred(all.w / 2, 210, line2, GREY, 0);
        button(280, "OK", BLUE);
        break;
    }
    gfx_present();
}

void manage_draw(void) { draw(); }

void manage_open(void)
{
    memset(&finger, 0, sizeof finger);
    finger.down = true; /* the touch that opened the Menu is not one of its own */
    show(MENU);
}

/* Returns from a message, or after "Back". */
static void go(screen_t to)
{
    show(to);
    if (to == MENU || to == SOURCES) {
        port_media_close(media);
    }
    if (to == REMOVE_LIST) {
        find_pods();
    } else if (to == BROWSE) {
        list_folder();
    }
}

bool manage_tap(int x, int y)
{
    const int width = gfx_screen().w;
    const bool list = screen == REMOVE_LIST || screen == BROWSE;
    const int down = y - ROW_TOP + (list ? *list_scroll() : 0);
    const int item = y >= BAR_H && down >= 0 ? down / ROW_H : -1;
    const bool buttons = y >= BUTTON_Y && y < BUTTON_Y + BUTTON_H;

    if (screen != MESSAGE && y < BAR_H && x < 140) {
        switch (screen) {
        case MENU:
            port_media_close(media);
            return false;
        case REMOVE_ASK:
            go(REMOVE_LIST);
            break;
        case INSTALL_ASK:
            go(BROWSE);
            break;
        case BROWSE:
            if (depth > 0) {
                depth--;
                browse_scroll = 0;
                go(BROWSE);
            } else {
                go(SOURCES);
            }
            break;
        default:
            go(MENU);
            break;
        }
        return true;
    }
    switch (screen) {
    case MENU:
        if (item == 0) {
            go(SOURCES);
        } else if (item == 1) {
            remove_scroll = 0;
            go(REMOVE_LIST);
        } else if (item == 2) {
            ask_repair();
        } else if (item == 3) {
            show(ERASE_ASK);
        }
        break;
    case REMOVE_LIST: {
        char name[KPOD_NAME_LEN];
        if (item >= 0 && item < (int)place_count && pod_name(places[item], name)) {
            chosen = places[item];
            snprintf(line1, sizeof line1, "Remove %.31s?", name);
            snprintf(line2, sizeof line2, "You can install it again from its .kpod file.");
            show(REMOVE_ASK);
        }
        break;
    }
    case SOURCES:
        if (item >= 0 && item < (int)port_media_count()) {
            open_source((uint32_t)item);
        }
        break;
    case BROWSE:
        if (item >= 0 && item < shown_count) {
            const fat_entry_t entry = shown[item];
            if (!entry.is_dir) {
                open_file(&entry);
            } else if (depth + 1 < DEPTH) {
                folder[++depth] = entry.cluster;
                browse_scroll = 0;
                go(BROWSE);
            }
        }
        break;
    case REPAIR_ASK:
        if (buttons && x >= 130 && x < 370) {
            go(MENU);
        } else if (buttons && x >= 430 && x < width - 130) {
            repair();
        }
        break;
    case ERASE_ASK:
        if (buttons && x >= 130 && x < 370) {
            go(MENU);
        } else if (buttons && x >= 430 && x < 670) {
            show(ERASE_SURE);
        }
        break;
    case ERASE_SURE:
        if (buttons && x >= 130 && x < 370) {
            erase_all();
        } else if (buttons && x >= 430 && x < 670) {
            go(MENU);
        }
        break;
    case REMOVE_ASK:
    case INSTALL_ASK:
        if (buttons && x >= 130 && x < 370) {
            go(screen == REMOVE_ASK ? REMOVE_LIST : BROWSE);
        } else if (buttons && x >= 430 && x < width - 130) {
            if (screen == REMOVE_ASK) {
                remove_pod();
            } else {
                install();
            }
        }
        break;
    case MESSAGE:
        if (buttons && x >= 280 && x < 520) {
            go(after);
        }
        break;
    }
    return width > 0;
}

bool manage_touch(bool down, int x, int y)
{
    const bool list = screen == REMOVE_LIST || screen == BROWSE;
    const bool was = finger.down;
    bool stay = true;

    finger.down = down;
    if (down && !was) {
        const bool moving = finger.speed != 0; /* this touch only stops the list */
        finger.speed = 0;
        finger.tracking = list && y >= BAR_H;
        finger.dragged = moving;
        finger.x = x;
        finger.y = finger.last = y;
        if (!finger.tracking) {
            stay = manage_tap(x, y); /* buttons and the title bar act at once */
        }
    } else if (down && finger.tracking) {
        finger.dragged = finger.dragged || y - finger.y > DRAG_MIN || finger.y - y > DRAG_MIN;
        if (finger.dragged) {
            finger.speed = finger.last - y;
            scroll_by(finger.speed);
            finger.last = y;
        }
    } else if (!down && finger.tracking) {
        finger.tracking = false;
        if (!finger.dragged) {
            stay = manage_tap(finger.x, finger.y); /* a list row acts when the finger lifts */
        }
    } else if (!down && list && finger.speed != 0) {
        scroll_by(finger.speed);
        finger.speed -= finger.speed / 10 + (finger.speed > 0 ? 1 : finger.speed < 0 ? -1 : 0);
    }
    return stay;
}
