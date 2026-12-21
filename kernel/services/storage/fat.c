/* Everything read from the card is checked before use: it may be damaged or hostile. */
#include "fat.h"

#include <string.h>

#define NONE 0xFFFFFFFFU

static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }

static uint32_t le32(const uint8_t *p) { return (uint32_t)le16(p) | ((uint32_t)le16(p + 2) << 16); }

static const uint8_t *sector(fat_t *fat, uint32_t number)
{
    if (fat->cached != number) {
        fat->cached = NONE;
        if (!fat->read(fat->ctx, number, fat->sector)) {
            return NULL;
        }
        fat->cached = number;
    }
    return fat->sector;
}

static bool is_boot_sector(const uint8_t *s)
{
    return le16(s + 510) == 0xAA55 && le16(s + 11) == FAT_SECTOR && s[13] != 0 &&
           (s[13] & (s[13] - 1)) == 0 && le16(s + 14) != 0 && (s[16] == 1 || s[16] == 2);
}

bool fat_mount(fat_t *fat, fat_read_fn read, void *ctx)
{
    uint32_t start = 0;

    memset(fat, 0, sizeof *fat);
    fat->read = read;
    fat->ctx = ctx;
    fat->cached = NONE;

    const uint8_t *s = sector(fat, 0);
    if (s == NULL || le16(s + 510) != 0xAA55) {
        return false;
    }
    if (!is_boot_sector(s)) {
        start = le32(s + 446 + 8); /* first partition of the table */
        s = start != 0 ? sector(fat, start) : NULL;
        if (s == NULL || !is_boot_sector(s)) {
            return false;
        }
    }
    const uint32_t reserved = le16(s + 14), copies = s[16], root_entries = le16(s + 17);
    const uint32_t total = le16(s + 19) != 0 ? le16(s + 19) : le32(s + 32);
    const uint32_t fat_sectors = le16(s + 22) != 0 ? le16(s + 22) : le32(s + 36);

    fat->cluster_sectors = s[13];
    fat->root_sectors = (root_entries * 32U + FAT_SECTOR - 1U) / FAT_SECTOR;
    fat->fat_start = start + reserved;
    fat->root_start = fat->fat_start + copies * fat_sectors;
    fat->data_start = fat->root_start + fat->root_sectors;

    const uint32_t before_data = fat->data_start - start;
    if (fat_sectors == 0 || fat_sectors > 0x400000U || total <= before_data) {
        return false;
    }
    fat->clusters = (total - before_data) / fat->cluster_sectors;
    fat->fat32 = fat->clusters >= 65525U;
    fat->root_cluster = fat->fat32 ? le32(s + 44) : 0U;
    return fat->clusters >= 4085U; /* smaller volumes are FAT12 */
}

static bool valid(const fat_t *fat, uint32_t cluster)
{
    return cluster >= 2U && cluster - 2U < fat->clusters;
}

/* The cluster after this one, or NONE at the end of the chain. */
static uint32_t next(fat_t *fat, uint32_t cluster)
{
    const uint32_t width = fat->fat32 ? 4U : 2U;
    const uint8_t *s = sector(fat, fat->fat_start + cluster * width / FAT_SECTOR);
    if (s == NULL) {
        return NONE;
    }
    const uint8_t *p = s + (cluster * width) % FAT_SECTOR;
    const uint32_t value = fat->fat32 ? le32(p) & 0x0FFFFFFFU : le16(p);
    return valid(fat, value) ? value : NONE;
}

static uint32_t first_sector(const fat_t *fat, uint32_t cluster)
{
    return fat->data_start + (cluster - 2U) * fat->cluster_sectors;
}

/* Sector number "index" of a folder, or NONE past its end. */
static uint32_t dir_sector(fat_t *fat, uint32_t dir, uint32_t index)
{
    if (dir == FAT_ROOT) {
        if (!fat->fat32) {
            return index < fat->root_sectors ? fat->root_start + index : NONE;
        }
        dir = fat->root_cluster;
    }
    for (uint32_t skip = index / fat->cluster_sectors; skip > 0 && valid(fat, dir); skip--) {
        dir = next(fat, dir);
    }
    return valid(fat, dir) ? first_sector(fat, dir) + index % fat->cluster_sectors : NONE;
}

static void short_name(const uint8_t *raw, char *name)
{
    int n = 0;
    for (int i = 0; i < 11; i++) {
        if (i == 8 && raw[8] != ' ') {
            name[n++] = '.';
        }
        if (raw[i] != ' ') {
            char c = (char)raw[i];
            name[n++] = c >= 'A' && c <= 'Z' ? (char)(c + 32) : c >= 32 && c < 127 ? c : '?';
        }
    }
    name[n] = '\0';
}

bool fat_entry(fat_t *fat, uint32_t dir, uint32_t index, fat_entry_t *entry)
{
    static const uint8_t place[13] = {1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30};
    char name[FAT_NAME_MAX];
    bool named = false;
    uint32_t found = 0;

    memset(name, 0, sizeof name);
    /* A folder holds at most 65536 items, which is 4096 sectors. */
    for (uint32_t n = 0; n < 4096U; n++) {
        const uint32_t at = dir_sector(fat, dir, n);
        if (at == NONE) {
            return false;
        }
        for (uint32_t offset = 0; offset < FAT_SECTOR; offset += 32) {
            const uint8_t *s = sector(fat, at);
            if (s == NULL || s[offset] == 0) {
                return false;
            }
            const uint8_t *raw = s + offset;
            if (raw[0] == 0xE5) {
                named = false;
                continue;
            }
            if (raw[11] == 0x0F) { /* a piece of a long name, last piece first */
                if (raw[0] & 0x40) {
                    memset(name, 0, sizeof name);
                    named = true;
                }
                const uint32_t part = (raw[0] & 0x1FU) - 1U;
                for (uint32_t i = 0; named && part < 20U && i < 13U; i++) {
                    const uint32_t to = part * 13U + i;
                    const uint16_t c = le16(raw + place[i]);
                    if (to < FAT_NAME_MAX - 1 && c != 0 && c != 0xFFFF) {
                        name[to] = c >= 32 && c < 127 ? (char)c : '?';
                    }
                }
                continue;
            }
            const bool skip = (raw[11] & 0x0E) != 0 || raw[0] == '.'; /* hidden, system, label */
            if (!skip && found++ == index) {
                if (named && name[0] != '\0') {
                    memcpy(entry->name, name, sizeof entry->name);
                } else {
                    short_name(raw, entry->name);
                }
                entry->is_dir = (raw[11] & 0x10) != 0;
                entry->cluster = le16(raw + 26) | ((uint32_t)le16(raw + 20) << 16);
                if (!fat->fat32) {
                    entry->cluster &= 0xFFFFU;
                }
                entry->size = le32(raw + 28);
                return true;
            }
            named = false;
        }
    }
    return false;
}

bool fat_load(fat_t *fat, const fat_entry_t *file, uint8_t *buffer, uint32_t room)
{
    uint32_t cluster = file->cluster, done = 0;

    if (file->is_dir || file->size > room) {
        return false;
    }
    while (done < file->size) {
        if (!valid(fat, cluster)) {
            return false;
        }
        for (uint32_t i = 0; i < fat->cluster_sectors && done < file->size; i++) {
            const uint8_t *s = sector(fat, first_sector(fat, cluster) + i);
            if (s == NULL) {
                return false;
            }
            const uint32_t n = file->size - done < FAT_SECTOR ? file->size - done : FAT_SECTOR;
            memcpy(buffer + done, s, n);
            done += n;
        }
        cluster = next(fat, cluster);
    }
    return true;
}

void fat_file_open(fat_file_t *file, const fat_entry_t *entry)
{
    *file = (fat_file_t){entry->cluster, entry->is_dir ? 0U : entry->size, 0, entry->cluster, 0};
}

int32_t fat_file_read(fat_t *fat, fat_file_t *file, void *buffer, uint32_t len)
{
    const uint32_t cluster_bytes = fat->cluster_sectors * FAT_SECTOR;
    uint8_t *to = buffer;
    uint32_t done = 0;

    if (file->position > file->size) {
        file->position = file->size;
    }
    if (len > file->size - file->position) {
        len = file->size - file->position;
    }
    if (len > 0x7FFFFFFFU) {
        len = 0x7FFFFFFFU;
    }
    while (done < len) {
        const uint32_t wanted = file->position / cluster_bytes;
        if (wanted < file->index) { /* the chain only runs forwards */
            file->cluster = file->first;
            file->index = 0;
        }
        while (file->index < wanted && valid(fat, file->cluster)) {
            file->cluster = next(fat, file->cluster);
            file->index++;
        }
        if (!valid(fat, file->cluster)) {
            return -1;
        }
        const uint32_t within = file->position % cluster_bytes;
        const uint32_t at = first_sector(fat, file->cluster) + within / FAT_SECTOR;
        const uint32_t offset = file->position % FAT_SECTOR;
        uint32_t n = FAT_SECTOR - offset;
        if (offset == 0 && len - done >= FAT_SECTOR && fat->read_many != NULL) {
            /* Whole sectors, as far as this cluster goes, straight into the buffer. */
            uint32_t count = fat->cluster_sectors - within / FAT_SECTOR;
            if (count > (len - done) / FAT_SECTOR) {
                count = (len - done) / FAT_SECTOR;
            }
            if (!fat->read_many(fat->ctx, at, to + done, count)) {
                return -1;
            }
            n = count * FAT_SECTOR;
        } else {
            const uint8_t *s = sector(fat, at);
            if (s == NULL) {
                return -1;
            }
            n = n < len - done ? n : len - done;
            memcpy(to + done, s + offset, n);
        }
        done += n;
        file->position += n;
    }
    return (int32_t)done;
}
