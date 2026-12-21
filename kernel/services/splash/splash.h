/* The logo shown while EmbrinOS starts. */
#ifndef EMBRIN_SPLASH_H
#define EMBRIN_SPLASH_H

#include <stdint.h>

typedef struct {
    uint16_t x, y, length, color;
} splash_run_t;

extern const uint16_t splash_logo_width, splash_logo_height;
extern const splash_run_t splash_logo[];
extern const uint32_t splash_logo_runs;

/* Draws the logo in the middle of a white screen; show it with gfx_present. */
void splash_draw(void);

#endif
