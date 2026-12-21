/* Host test for kernel/pod_stream.c: a Pod installed in pieces equals one installed whole.
 * gcc -std=c11 -Ikernel/include -Ikernel -Ikernel/services/sign tests/test_pod_stream.c
 *     kernel/pod_stream.c kernel/pod_image.c -o test && ./test */
#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pod_image.h"
#include "pod_stream.h"

#define IMAGE 70001U /* not a multiple of 4: the last piece is short */
#define WORDS 900U

static uint8_t file[200000], reference[200000], out[200000], table[8192], work[8192];
static uint32_t file_size;

static bool read_file(void *ctx, uint32_t pos, uint8_t *buf, uint32_t len)
{
    (void)ctx;
    if (pos + len > file_size) {
        return false;
    }
    memcpy(buf, file + pos, len);
    return true;
}

static bool write_out(void *ctx, uint32_t pos, const uint8_t *data, uint32_t len)
{
    (void)ctx;
    memcpy(out + pos, data, len);
    return true;
}

static void build(void)
{
    kpod_header_t h = {0};
    uint32_t offsets[WORDS];

    for (uint32_t i = 0; i < sizeof file; i++) {
        file[i] = (uint8_t)(i * 7U + (i >> 8));
    }
    h.magic = KPOD_MAGIC;
    h.header_version = KPOD_HEADER_VERSION;
    h.flash_addr = 0x91180000U;
    h.image_size = IMAGE;
    for (uint32_t i = 0; i < WORDS; i++) { /* spread over the image, not in order */
        offsets[i] = (96U + i * 77U * 4U) % (IMAGE - 8U) & ~3U;
        const uint32_t word = 0x91180000U + i * 16U;
        memcpy(file + offsets[i], &word, 4);
    }
    memcpy(file, &h, sizeof h);
    uint32_t crc = 0xFFFFFFFFU;
    crc = kpod_image_crc_feed(crc, 0, file, IMAGE, IMAGE) ^ 0xFFFFFFFFU;
    memcpy(file + offsetof(kpod_header_t, crc32), &crc, 4);
    const uint32_t head[3] = {KPOD_RELOC_MAGIC, WORDS,
                              kpod_crc32_update(0xFFFFFFFFU, (const uint8_t *)offsets, WORDS * 4U) ^ 0xFFFFFFFFU};
    memcpy(file + IMAGE, head, sizeof head);
    memcpy(file + IMAGE + sizeof head, offsets, sizeof offsets);
    file_size = IMAGE + (uint32_t)sizeof head + WORDS * 4U;
}

int main(void)
{
    build();
    for (uint32_t chunk = 4096; chunk <= 8192; chunk += 4096) {
        for (uint32_t pieces = 4096; pieces <= 8192; pieces += 4000) {
            kpod_scan_t scan;
            kpod_scan_begin(&scan, table, sizeof table);
            for (uint32_t at = 0; at < file_size; at += pieces) { /* as the verifying pass reads it */
                kpod_scan_observe(&scan, at, file + at, file_size - at < pieces ? file_size - at : pieces);
            }
            assert(kpod_scan_end(&scan, file_size) == NULL);
            assert(scan.reloc_count == WORDS && scan.stored == file_size);

            for (uint32_t to = 0x91180000U; to <= 0x91180000U + 0x40000U * 3U; to += 0x40000U) {
                memcpy(reference, file, file_size);
                if (to != 0x91180000U) {
                    assert(kpod_relocate(reference, file_size, to) == NULL);
                }
                memset(out, 0xAA, sizeof out);
                assert(kpod_stream_write(&scan, to, read_file, NULL, write_out, NULL, work, chunk) == NULL);
                assert(memcmp(reference, out, file_size) == 0);
                assert(out[file_size] == 0xAA);
            }
        }
    }
    /* a damaged byte in the image is caught by the checksum */
    file[5000] ^= 1;
    kpod_scan_t bad;
    kpod_scan_begin(&bad, table, sizeof table);
    kpod_scan_observe(&bad, 0, file, file_size);
    assert(kpod_scan_end(&bad, file_size) != NULL);
    puts("pod stream: ok");
    return 0;
}
