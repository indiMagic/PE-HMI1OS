/* USB host on USBHS (connector J3): one USB memory stick, read by sectors. Polled, no interrupts. */
#ifndef USBH_H
#define USBH_H

#include <stdbool.h>
#include <stdint.h>

/* Powers the port and follows plug and unplug; call often. Returns true while a memory stick is
 * plugged in and ready to read. */
bool usbh_poll(void);
/* Switches the port and its power off. */
void usbh_stop(void);
/* Waits up to timeout_ms for a stick to be ready; NULL, or why there is none. */
const char *usbh_open(uint32_t timeout_ms);
/* Reads count 512-byte sectors of the stick. */
bool usbh_read(uint32_t lba, uint8_t *buffer, uint32_t count);

#endif
