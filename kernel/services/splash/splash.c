#include "splash.h"

#include "graphics.h"

void splash_draw(void)
{
    const gfx_rect_t screen = gfx_screen();
    const int left = (screen.w - splash_logo_width) / 2;
    const int top = (screen.h - splash_logo_height) / 2;

    gfx_fill(screen, screen, 0xFFFFU);
    for (uint32_t i = 0; i < splash_logo_runs; i++) {
        const splash_run_t *r = &splash_logo[i];
        gfx_fill(screen, (gfx_rect_t){left + r->x, top + r->y, r->length, 1}, r->color);
    }
}
