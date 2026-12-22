/* Tones: eight keys from C to C; touching one plays its note on the speaker (a sine with a short
 * fade-out). Small on purpose: it draws with the kernel's calls and makes its sound on the fly. */
#include <math.h>
#include <stdint.h>

#include "embrin/kgate.h"

#define KEYS 8
#define TABLE 256
#define CHUNK 480                  /* 10 ms of sound per write */
#define NOTE_FRAMES (KG_AUDIO_RATE * 6 / 10) /* 0.6 s */

static const char *const names[KEYS] = {"C", "D", "E", "F", "G", "A", "B", "C"};
static const float freqs[KEYS] = {261.63f, 293.66f, 329.63f, 349.23f, 392.00f, 440.00f, 493.88f, 523.25f};
static const uint16_t colors[KEYS] = {0xF800, 0xFBE0, 0xFFE0, 0x07E0, 0x07FF, 0x001F, 0x781F, 0xF81F};

static int16_t sine[TABLE];
static int16_t chunk[CHUNK * 2];

static int width, height;

static void draw_key(int k, int pressed)
{
    const int w = width / KEYS;
    const int x = k * w;
    (void)kg_fill_rect(x + 4, 4, w - 8, height - 8, pressed ? 0xFFFF : colors[k]);
    (void)kg_draw_text(x + w / 2 - 6, height - 60, names[k], 1, pressed ? colors[k] : 0x0000);
}

int pod_main(void)
{
    const uint32_t size = kg_screen_size();
    width = (int)(size >> 16);
    height = (int)(size & 0xFFFFU);
    for (int i = 0; i < TABLE; i++) {
        sine[i] = (int16_t)(sinf(6.2831853f * (float)i / TABLE) * 28000.0f);
    }
    (void)kg_fill_rect(0, 0, width, height, 0x0000);
    for (int k = 0; k < KEYS; k++) {
        draw_key(k, 0);
    }
    if (kg_audio_start(KG_AUDIO_RATE) < 0) {
        (void)kg_draw_text(20, 20, "No sound on this board", 22, 0xFFFF);
    }

    uint32_t seen = KG_TOUCH_PRESS(kg_touch());
    int key = -1, lit = -1;
    uint32_t phase = 0, step = 0, left = 0; /* phase: 24.8 fixed point index into the table */
    uint32_t written = 0;                   /* frames queued since the start */
    for (;;) {
        const uint32_t t = kg_touch();
        if (KG_TOUCH_PRESS(t) != seen) {
            seen = KG_TOUCH_PRESS(t);
            key = KG_TOUCH_X(t) * KEYS / width;
            key = key < 0 ? 0 : key >= KEYS ? KEYS - 1 : key;
            step = (uint32_t)(freqs[key] * TABLE * 256.0f / KG_AUDIO_RATE);
            left = NOTE_FRAMES;
            if (lit >= 0) {
                draw_key(lit, 0);
            }
            lit = key;
            draw_key(lit, 1);
        }
        if (lit >= 0 && !KG_TOUCH_DOWN(t) && left < NOTE_FRAMES / 2) {
            draw_key(lit, 0);
            lit = -1;
        }
        /* Keep only about 30 ms queued, so a new note starts at once. */
        if (left > 0 && written - (uint32_t)kg_audio_played() < 3U * CHUNK) {
            int n = 0;
            for (; n < CHUNK && left > 0; n++, left--) {
                const int32_t env = (int32_t)(left > 4800 ? 4800 : left); /* fade out over the last 0.1 s */
                const int16_t v = (int16_t)(sine[(phase >> 8) & (TABLE - 1)] * env / 4800);
                chunk[2 * n] = chunk[2 * n + 1] = v;
                phase += step;
            }
            const int32_t took = kg_audio_write(chunk, (uint32_t)n);
            written += took > 0 ? (uint32_t)took : 0U;
        }
        kg_sleep_ms(left > 0 ? 5 : 15);
    }
}
