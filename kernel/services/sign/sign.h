/* Checks that a .kpod file was signed with the private key that belongs to this system (POD-05).
 * A signed file is: the image, its relocation table if any, then "SIG1" and an ECDSA P-256
 * signature (r then s) of the SHA-256 of everything before. Plain C, tested on the PC. */
#ifndef EMBRIN_SIGN_H
#define EMBRIN_SIGN_H

#include <stdbool.h>
#include <stdint.h>

#define KPOD_SIGN_MAGIC 0x31474953U /* "SIG1" as little-endian bytes */
#define KPOD_SIGN_BYTES 68U         /* magic and signature */

/* The public key, X then Y; written by tools/kpod-sign.py. */
extern const uint8_t kpod_public_key[64];

/* Returns NULL and sets *signed_size to the length without the signature, or why the file may
 * not be installed. */
const char *kpod_verify(const uint8_t *file, uint32_t file_size, uint32_t *signed_size);

/* Reads len bytes of a file from byte pos into buf; false if it cannot. */
typedef bool (*kpod_read_fn)(void *ctx, uint32_t pos, uint8_t *buf, uint32_t len);
/* Sees each piece of a file as it is read, from the front to the end of what is signed. */
typedef void (*kpod_observe_fn)(void *ctx, uint32_t pos, const uint8_t *data, uint32_t len);

/* Like kpod_verify, for a file too large to hold: it is read in pieces of up to buf_size bytes
 * (at least 4096, a multiple of 4), and "observe", if given, sees every piece too. */
const char *kpod_verify_stream(kpod_read_fn read, void *ctx, uint32_t file_size, uint8_t *buf,
                               uint32_t buf_size, kpod_observe_fn observe, void *observe_ctx,
                               uint32_t *signed_size);

#endif
