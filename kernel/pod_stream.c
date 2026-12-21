#include "pod_stream.h"

#include <stddef.h>
#include <string.h>

#include "pod_image.h"

void kpod_scan_begin(kpod_scan_t *scan, uint8_t *table, uint32_t room)
{
    memset(scan, 0, sizeof *scan);
    scan->table = table;
    scan->table_room = room;
    scan->crc = 0xFFFFFFFFU;
}

void kpod_scan_observe(void *context, uint32_t pos, const uint8_t *data, uint32_t len)
{
    kpod_scan_t *scan = context;

    if (pos == 0 && len >= sizeof scan->h) {
        memcpy(&scan->h, data, sizeof scan->h);
        scan->header_seen = true;
    }
    if (!scan->header_seen) {
        return;
    }
    const uint32_t image = scan->h.image_size;
    scan->crc = kpod_image_crc_feed(scan->crc, pos, data, len, image);
    if (pos + len > image) { /* what follows the image */
        const uint32_t from = pos > image ? pos : image;
        const uint32_t n = pos + len - from;
        const uint32_t at = from - image;
        if (at <= scan->table_room && n <= scan->table_room - at) {
            memcpy(scan->table + at, data + (from - pos), n);
        }
        scan->table_len = at + n;
    }
}

const char *kpod_scan_end(kpod_scan_t *scan, uint32_t signed_size)
{
    uint32_t head[3];
    const kpod_header_t *h = &scan->h;

    if (!scan->header_seen || h->magic != KPOD_MAGIC) {
        return "not a Pod image";
    }
    if (h->image_size < sizeof *h || h->image_size > signed_size) {
        return "the file is cut short";
    }
    if ((scan->crc ^ 0xFFFFFFFFU) != h->crc32) {
        return "checksum mismatch";
    }
    scan->reloc_count = 0;
    scan->stored = h->image_size;
    if (scan->table_len < sizeof head) {
        return NULL; /* no address table: the Pod can only go where it was linked */
    }
    if (scan->table_len > scan->table_room) {
        return "the address table is too large";
    }
    memcpy(head, scan->table, sizeof head);
    if (head[0] != KPOD_RELOC_MAGIC) {
        return NULL;
    }
    if (head[1] > (scan->table_len - sizeof head) / 4U ||
        (kpod_crc32_update(0xFFFFFFFFU, scan->table + sizeof head, head[1] * 4U) ^ 0xFFFFFFFFU) !=
            head[2]) {
        return "damaged address table";
    }
    for (uint32_t i = 0; i < head[1]; i++) {
        uint32_t at;
        memcpy(&at, scan->table + sizeof head + i * 4U, 4);
        if ((at & 3U) != 0 || at > h->image_size - 4U) {
            return "damaged address table";
        }
    }
    scan->reloc_count = head[1];
    scan->stored = h->image_size + (uint32_t)sizeof head + head[1] * 4U;
    return NULL;
}

/* Moves the address words that lie in this piece of the image. */
static void patch(const kpod_scan_t *scan, uint32_t delta, uint32_t pos, uint8_t *data, uint32_t len)
{
    const uint8_t *entries = scan->table + 12;

    for (uint32_t i = 0; i < scan->reloc_count; i++) {
        uint32_t at, word;
        memcpy(&at, entries + i * 4U, 4);
        if (at >= pos && at - pos < len) {
            memcpy(&word, data + (at - pos), 4);
            word += delta;
            memcpy(data + (at - pos), &word, 4);
        }
    }
}

const char *kpod_stream_write(const kpod_scan_t *scan, uint32_t new_addr, kpod_read_fn read,
                              void *read_ctx, kpod_write_fn write, void *write_ctx, uint8_t *buf,
                              uint32_t buf_size)
{
    const uint32_t image = scan->h.image_size, stored = scan->stored;
    const uint32_t delta = new_addr - scan->h.flash_addr;
    uint32_t crc = scan->h.crc32;

    if (buf_size < 4096U || (buf_size & 3U) != 0) {
        return "no room to work in";
    }
    if (delta != 0) {
        if (scan->reloc_count == 0) {
            return "built for one place only";
        }
        /* First pass: what the checksum will be once the addresses have moved. */
        uint32_t run = 0xFFFFFFFFU;
        for (uint32_t pos = 0; pos < image;) {
            const uint32_t n = image - pos < buf_size ? image - pos : buf_size;
            if (!read(read_ctx, pos, buf, n)) {
                return "cannot be read";
            }
            patch(scan, delta, pos, buf, n);
            if (pos == 0) {
                memcpy(buf + offsetof(kpod_header_t, flash_addr), &new_addr, 4);
            }
            run = kpod_image_crc_feed(run, pos, buf, n, image);
            pos += n;
        }
        crc = run ^ 0xFFFFFFFFU;
    }
    for (uint32_t pos = 0; pos < stored;) {
        const uint32_t n = stored - pos < buf_size ? stored - pos : buf_size;
        if (!read(read_ctx, pos, buf, n)) {
            return "cannot be read";
        }
        if (delta != 0) {
            patch(scan, delta, pos, buf, n);
        }
        if (pos == 0) {
            memcpy(buf + offsetof(kpod_header_t, flash_addr), &new_addr, 4);
            memcpy(buf + offsetof(kpod_header_t, crc32), &crc, 4);
        }
        if (!write(write_ctx, pos, buf, n)) {
            return "the flash place was not written";
        }
        pos += n;
    }
    return NULL;
}
