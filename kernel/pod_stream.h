/* Installs a .kpod file that is too large to hold in memory: it is read and written in pieces.
 * Plain C, tested on the PC. The order is: kpod_verify_stream (sign.h) with kpod_scan_observe
 * as the observer, then kpod_scan_end, then kpod_stream_write. */
#ifndef EMBRIN_POD_STREAM_H
#define EMBRIN_POD_STREAM_H

#include <stdbool.h>
#include <stdint.h>

#include "embrin/pod.h"
#include "sign.h"

typedef struct {
    kpod_header_t h;
    uint32_t crc;         /* of the image, while it is read */
    uint8_t *table;       /* where what follows the image is kept: the relocation table */
    uint32_t table_room;  /* bytes that fit there */
    uint32_t table_len;   /* bytes seen after the image */
    uint32_t reloc_count; /* address words in the table, after kpod_scan_end */
    uint32_t stored;      /* bytes kept in flash: image and table, after kpod_scan_end */
    bool header_seen;
} kpod_scan_t;

/* Writes len bytes of the stored file from byte pos; false if it cannot. */
typedef bool (*kpod_write_fn)(void *ctx, uint32_t pos, const uint8_t *data, uint32_t len);

/* Starts a scan; the bytes after the image are collected in table[0..room). */
void kpod_scan_begin(kpod_scan_t *scan, uint8_t *table, uint32_t room);
/* Sees one piece of the signed part of the file (use it as the observer of kpod_verify_stream). */
void kpod_scan_observe(void *scan, uint32_t pos, const uint8_t *data, uint32_t len);
/* After the whole signed part was seen: checks the image checksum and the address table, and
 * sets reloc_count and stored. Returns NULL, or why the file may not be installed. */
const char *kpod_scan_end(kpod_scan_t *scan, uint32_t signed_size);
/* Reads the file again and writes the image and its table to "write", moved to new_addr (its
 * address words changed, the checksum set again). buf is working room: at least 4096 bytes, a
 * multiple of 4. Returns NULL, or why it failed. */
const char *kpod_stream_write(const kpod_scan_t *scan, uint32_t new_addr, kpod_read_fn read,
                              void *read_ctx, kpod_write_fn write, void *write_ctx, uint8_t *buf,
                              uint32_t buf_size);

#endif
