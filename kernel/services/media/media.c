#include "media.h"

#include <stdbool.h>
#include <string.h>

#include "embrin/kgate.h"
#include "embrin/port.h"
#include "fat.h"

#define MOVIES_MAX 64U

static fat_t fat;
static fat_file_t file;
static fat_entry_t movies[MOVIES_MAX];
static uint32_t count, source;
static bool opened, playing;

static bool read_one(void *ctx, uint32_t sector, uint8_t *buffer)
{
    (void)ctx;
    return port_media_read(source, sector, buffer);
}

static bool read_many(void *ctx, uint32_t sector, uint8_t *buffer, uint32_t sectors)
{
    (void)ctx;
    return port_media_read_many(source, sector, buffer, sectors);
}

static char lower(char c)
{
    return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c;
}

static bool same(const char *a, const char *b)
{
    while (*a != '\0' && lower(*a) == lower(*b)) {
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

static void list(uint32_t folder)
{
    fat_entry_t e;

    for (uint32_t i = 0; i < 1024U && count < MOVIES_MAX && fat_entry(&fat, folder, i, &e); i++) {
        const size_t n = strlen(e.name);
        if (!e.is_dir && n > 4 && (same(e.name + n - 4, ".emv") || same(e.name + n - 4, ".avi")) &&
            e.size <= 0x7FFFFFFFU) {
            movies[count++] = e;
        }
    }
}

int32_t media_open(uint32_t which)
{
    media_close();
    if (which >= port_media_count()) {
        return KG_ERR_MEDIA;
    }
    const char *error = port_media_open(which);
    if (error != NULL) {
        port_log(error);
        return strstr(error, "embrin.cfg") != NULL ? KG_ERR_OFF : KG_ERR_ABSENT;
    }
    source = which;
    opened = true;
    if (!fat_mount(&fat, read_one, NULL)) {
        media_close();
        return KG_ERR_FORMAT;
    }
    fat.read_many = read_many;
    list(FAT_ROOT);
    fat_entry_t e;
    for (uint32_t i = 0; i < 1024U && fat_entry(&fat, FAT_ROOT, i, &e); i++) {
        if (e.is_dir && same(e.name, "movies")) {
            list(e.cluster);
            break;
        }
    }
    return (int32_t)count;
}

const char *media_name(uint32_t index)
{
    return index < count ? movies[index].name : NULL;
}

int32_t media_play(uint32_t index)
{
    if (!opened || index >= count) {
        return KG_ERR_MEDIA;
    }
    fat_file_open(&file, &movies[index]);
    playing = true;
    return (int32_t)file.size;
}

int32_t media_read(uint8_t *buffer, uint32_t len)
{
    if (!playing) {
        return KG_ERR_MEDIA;
    }
    const int32_t n = fat_file_read(&fat, &file, buffer, len);
    return n < 0 ? KG_ERR_MEDIA : n;
}

int32_t media_seek(uint32_t position)
{
    if (!playing || position > file.size) {
        return KG_ERR_MEDIA;
    }
    file.position = position;
    return 0;
}

void media_close(void)
{
    if (opened) {
        port_media_close(source);
    }
    opened = playing = false;
    count = 0;
}
