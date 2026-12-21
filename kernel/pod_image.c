#include "pod_image.h"

#include <stddef.h>
#include <string.h>

#include "embrin/kgate.h"

#define MIN_STACK 1024U

/* Four bits at a time: images can be many megabytes. */
uint32_t kpod_crc32_update(uint32_t crc, const uint8_t *data, uint32_t len)
{
    static const uint32_t table[16] = {
        0x00000000, 0x1DB71064, 0x3B6E20C8, 0x26D930AC, 0x76DC4190, 0x6B6B51F4, 0x4DB26158,
        0x5005713C, 0xEDB88320, 0xF00F9344, 0xD6D6A3E8, 0xCB61B38C, 0x9B64C2B0, 0x86D3D2D4,
        0xA00AE278, 0xBDBDF21C};

    while (len--) {
        crc ^= *data++;
        crc = (crc >> 4) ^ table[crc & 15U];
        crc = (crc >> 4) ^ table[crc & 15U];
    }
    return crc;
}

/* CRC of an image with its checksum field read as zero. */
static uint32_t image_crc(const uint8_t *image, uint32_t size)
{
    static const uint8_t zero[4];
    const uint32_t at = offsetof(kpod_header_t, crc32);
    uint32_t crc = kpod_crc32_update(0xFFFFFFFFU, image, at);
    crc = kpod_crc32_update(crc, zero, sizeof zero);
    return kpod_crc32_update(crc, image + at + 4, size - at - 4) ^ 0xFFFFFFFFU;
}

const char *kpod_relocate(uint8_t *file, uint32_t file_size, uint32_t new_addr)
{
    kpod_header_t h;
    uint32_t head[3];

    memcpy(&h, file, sizeof h);
    if (h.image_size < sizeof h || file_size < h.image_size ||
        file_size - h.image_size < sizeof head) {
        return "built for one place only";
    }
    const uint8_t *table = file + h.image_size;
    const uint32_t room = file_size - h.image_size - sizeof head;
    memcpy(head, table, sizeof head);
    table += sizeof head;
    if (head[0] != KPOD_RELOC_MAGIC || head[1] > room / 4U ||
        (kpod_crc32_update(0xFFFFFFFFU, table, head[1] * 4U) ^ 0xFFFFFFFFU) != head[2]) {
        return "damaged address table";
    }
    const uint32_t delta = new_addr - h.flash_addr;
    for (uint32_t i = 0; i < head[1]; i++) {
        uint32_t at, word;
        memcpy(&at, table + i * 4U, 4);
        if (at > h.image_size - 4U) {
            return "damaged address table";
        }
        memcpy(&word, file + at, 4);
        word += delta;
        memcpy(file + at, &word, 4);
    }
    memcpy(file + offsetof(kpod_header_t, flash_addr), &new_addr, 4);
    const uint32_t crc = image_crc(file, h.image_size);
    memcpy(file + offsetof(kpod_header_t, crc32), &crc, 4);
    return NULL;
}

bool kpod_range_ok(uint32_t ptr, uint32_t len, uint32_t base, uint32_t size)
{
    return ptr >= base && len <= size && ptr - base <= size - len;
}

const char *kpod_check_header(const kpod_header_t *header, const kpod_limits_t *limits)
{
    const kpod_header_t h = *header;

    if (h.magic != KPOD_MAGIC || h.header_version != KPOD_HEADER_VERSION) {
        return "not a Pod image";
    }
    if (h.arch != limits->arch) {
        return "built for another CPU";
    }
    if (h.api_major != KG_API_MAJOR || h.api_minor > KG_API_MINOR) {
        return "needs another KGate version";
    }
    if (h.flash_addr != limits->flash_addr) {
        return "linked for another flash address";
    }
    if (h.image_size < sizeof h || h.image_size > limits->flash_size) {
        return "does not fit its flash place";
    }
    if (limits->block != 0 &&
        (limits->offset % limits->block != 0 ||
         kpod_span(h.image_size, limits->block) > limits->flash_size)) {
        return "badly placed for its size";
    }
    if (h.ram_addr != limits->ram_addr || h.ram_size > limits->ram_size) {
        return "does not fit the Pod RAM";
    }
    if (h.stack_size < MIN_STACK || (h.stack_size & 7U) != 0 || h.stack_size > h.ram_size ||
        h.heap_size > h.ram_size - h.stack_size) {
        return "bad stack or heap size";
    }
    if (!kpod_range_ok(h.icon_offset, KPOD_ICON_BYTES, sizeof h, h.image_size - sizeof h) ||
        (h.icon_offset & 1U) != 0) {
        return "bad icon";
    }
    if ((h.entry & 1U) == 0 ||
        !kpod_range_ok(h.entry & ~1U, 2, h.flash_addr + sizeof h, h.image_size - sizeof h)) {
        return "bad entry point";
    }
    if (h.name[KPOD_NAME_LEN - 1] != '\0') {
        return "bad name";
    }
    return NULL;
}

const char *kpod_check(const uint8_t *image, const kpod_limits_t *limits)
{
    kpod_header_t h;
    memcpy(&h, image, sizeof h);

    const char *error = kpod_check_header(&h, limits);
    if (error != NULL) {
        return error;
    }
    return image_crc(image, h.image_size) == h.crc32 ? NULL : "checksum mismatch";
}

uint32_t kpod_image_crc_feed(uint32_t crc, uint32_t pos, const uint8_t *data, uint32_t len,
                             uint32_t image_size)
{
    static const uint8_t zero[4];
    const uint32_t at = offsetof(kpod_header_t, crc32);

    if (pos >= image_size) {
        return crc;
    }
    if (len > image_size - pos) {
        len = image_size - pos;
    }
    for (uint32_t i = 0; i < len;) {
        const uint32_t p = pos + i;
        uint32_t n = len - i;
        if (p < at) { /* up to the checksum field */
            n = n < at - p ? n : at - p;
            crc = kpod_crc32_update(crc, data + i, n);
        } else if (p < at + 4U) { /* the field itself counts as zero */
            n = n < at + 4U - p ? n : at + 4U - p;
            crc = kpod_crc32_update(crc, zero, n);
        } else {
            crc = kpod_crc32_update(crc, data + i, n);
        }
        i += n;
    }
    return crc;
}
