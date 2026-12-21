/* Checks on Pod images and Pod pointers. Plain C, tested on the PC. */
#ifndef EMBRIN_POD_IMAGE_H
#define EMBRIN_POD_IMAGE_H

#include <stdbool.h>
#include <stdint.h>

#include "embrin/pod.h"

typedef struct {
    uint32_t flash_addr; /* where the image is, and must have been linked for */
    uint32_t flash_size; /* room in that place */
    uint32_t ram_addr;   /* Pod RAM area */
    uint32_t ram_size;
    uint16_t arch;
    uint32_t block;  /* flash erase block; 0 to skip the placement check */
    uint32_t offset; /* of flash_addr from the start of the Pod area */
} kpod_limits_t;

/* Returns NULL if the image may run, else the reason it may not. image points at its
 * contents, which on the device is the same as limits->flash_addr. */
const char *kpod_check(const uint8_t *image, const kpod_limits_t *limits);

/* The same checks on the header alone: everything but the checksum of the image. */
const char *kpod_check_header(const kpod_header_t *header, const kpod_limits_t *limits);

/* CRC-32 of more bytes: start with 0xFFFFFFFF, and the result is the final value xor 0xFFFFFFFF. */
uint32_t kpod_crc32_update(uint32_t crc, const uint8_t *data, uint32_t len);

/* Feeds the piece of an image that starts at byte pos into a running CRC the way kpod_check
 * counts it (checksum field as zero, stopping at image_size); the pieces come in order. */
uint32_t kpod_image_crc_feed(uint32_t crc, uint32_t pos, const uint8_t *data, uint32_t len,
                             uint32_t image_size);

/* Moves a checked image, followed in "file" by its relocation table, to new_addr and sets its
 * checksum again. Returns NULL, or why it cannot be moved. */
const char *kpod_relocate(uint8_t *file, uint32_t file_size, uint32_t new_addr);

/* True if [ptr, ptr + len) lies inside [base, base + size) (GATE-04). */
bool kpod_range_ok(uint32_t ptr, uint32_t len, uint32_t base, uint32_t size);

#endif
