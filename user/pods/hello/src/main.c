/* Example Pod: uses its own heap, counts down, then returns to Home. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "embrin/kgate.h"

#define WHITE 0xFFFFU
#define GREEN 0x47E8U

static int launches; /* lives in the Pod's RAM, which is wiped when it ends */

static void show(int x, int y, const char *text, uint16_t color)
{
    (void)kg_draw_text(x, y, text, (uint32_t)strlen(text), color);
}

int pod_main(void)
{
    char *line = malloc(64); /* from the Pod's own heap */
    if (line == NULL) {
        return 1;
    }
    snprintf(line, 64, "Hello; run count in RAM is %d", ++launches);
    (void)kg_log(line, (uint32_t)strlen(line));
    show(40, 40, line, WHITE);
    show(40, 80, "My code runs from external flash", WHITE);

    for (int left = 9; left >= 0; left--) {
        snprintf(line, 64, "Back to Home in %d s", left);
        (void)kg_fill_rect(40, 160, 400, 32, 0);
        show(40, 160, line, GREEN);
        kg_sleep_ms(1000);
    }
    free(line);
    return 0;
}
