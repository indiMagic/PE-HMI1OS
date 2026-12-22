/* embrin.cfg: which drivers start, their settings and who owns each pin (CFG-01..06, PIN-01..02).
 * The file is kept as two copies with checksums. Plain C, tested on the PC. */
#ifndef EMBRIN_CONFIG_H
#define EMBRIN_CONFIG_H

#include <stdbool.h>
#include <stdint.h>

#include "embrin/port.h"

#define CONFIG_MAGIC 0x47464345U /* "ECFG" as little-endian bytes */
#define CONFIG_TEXT_MAX 4096U
#define CONFIG_DRIVERS 24U

/* In front of the text in flash. */
typedef struct {
    uint32_t magic;
    uint32_t sequence; /* the higher of two valid copies is used */
    uint32_t length;   /* bytes of text */
    uint32_t crc32;    /* of the text */
} config_header_t;

typedef struct {
    bool on[CONFIG_DRIVERS];
    uint32_t speed[CONFIG_DRIVERS]; /* baud or bit rate; 0 for the driver's own default */
    bool loopback[CONFIG_DRIVERS];  /* the driver hears itself, to test it without wires */
    bool dhcp;                      /* [ethernet] dhcp: the address comes from the router (default) */
    uint32_t ip, mask, gateway, dns; /* [ethernet] fixed address, first number in the lowest byte */
    char ssid[33];                  /* [wifi] ssid: the network to join; empty: no Wi-Fi */
    char password[65];              /* [wifi] password (WPA2); empty for an open network */
} config_t;

typedef void (*config_warn_fn)(const char *line);

/* The text of the newest valid copy and its length, or NULL. */
const char *config_newest(const uint8_t *const copy[2], const uint32_t size[2], uint32_t *length);
/* Sets "cfg" to the drivers' defaults, then applies "text" (may be NULL). Unknown keys and bad
 * values are reported and leave the default. */
void config_parse(config_t *cfg, const char *text, uint32_t length, config_warn_fn warn);
/* Turns off each enabled driver that needs a pin an earlier enabled one already owns. */
void config_claim_pins(config_t *cfg, config_warn_fn warn);
/* Builds a record (header and text) in "out"; returns its size, or 0 if it does not fit. */
uint32_t config_record(uint8_t *out, uint32_t room, const char *text, uint32_t length, uint32_t sequence);
/* Copies the text of the newest valid copy to "out" (at most "room" bytes); returns its length. */
uint32_t config_read(char *out, uint32_t room);
/* Writes "text" over the older copy with the next sequence number; false if that failed. */
bool config_save(const char *text, uint32_t length);
/* Reads the file from flash, gives out pins and starts the enabled drivers. False if there was
 * no valid file and the defaults are in use. */
bool config_start(void);

#endif
