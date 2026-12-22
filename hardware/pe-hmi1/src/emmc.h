/* eMMC on SDHI1: 4-bit bus, polled, one 512-byte sector at a time or in runs. */
#ifndef EMMC_H
#define EMMC_H

#include <stdbool.h>
#include <stdint.h>

/* Starts the card (reset, identify, 4-bit bus). Safe to call again; false if no card answers. */
bool emmc_init(void);
/* Size in 512-byte sectors, 0 before emmc_init succeeded. */
uint32_t emmc_sectors(void);
bool emmc_read(uint32_t lba, uint8_t *buffer, uint32_t count);
bool emmc_write(uint32_t lba, const uint8_t *data, uint32_t count);

#endif
