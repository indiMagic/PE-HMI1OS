/* Port-internal start-up steps of the PE-HMI1. */
#ifndef PORT_S7G2_H
#define PORT_S7G2_H

#include <stdbool.h>
#include <stdint.h>

bool port_sdram_init(void);   /* starts the 32 MB SDRAM and tests it */
void port_sandbox_init(void); /* MPU: privileged code sees all, Pods see nothing until protected */
bool port_display_init(void); /* GLCDC, 800 x 480 RGB565 */
bool port_touch_init(void);
void port_console_init(void);
void port_store_init(void);   /* eMMC: starts the card and loads the Pod places and embrin.cfg */

#endif
