/* Tries every header-pin driver once a second and shows what came back. A driver that
 * embrin.cfg leaves off shows as "off". */
#include <stdio.h>
#include <string.h>

#include "embrin/kgate.h"
#include "pg.h"

#define ROWS 8

static char value[ROWS][72];
static const char *const names[ROWS] = {"Serial", "CAN", "SPI", "I2C", "Analog A0", "Digital", "PWM D3", "Ethernet"};

static void serial(void)
{
    static char last[24] = "nothing yet";
    char in[24];

    if (kg_serial_write("EmbrinOS\n", 9) < 0) {
        strcpy(value[0], "off");
        return;
    }
    kg_sleep_ms(20);
    const int32_t n = kg_serial_read(in, sizeof in - 1);
    if (n > 0) {
        for (int i = 0; i < n; i++) {
            last[i] = in[i] >= 32 && in[i] < 127 ? in[i] : ' ';
        }
        last[n] = '\0';
    }
    snprintf(value[0], sizeof value[0], "sent 9 bytes, received: %s", last);
}

static void can(uint32_t count)
{
    const uint8_t data[4] = {(uint8_t)count, 2, 3, 4};
    uint8_t in[8];
    uint32_t id;
    const int32_t sent = kg_can_send(0x123, data, sizeof data);

    kg_sleep_ms(5);
    const int32_t n = kg_can_receive(&id, in);
    if (n >= 0) {
        snprintf(value[1], sizeof value[1], "received id 0x%03X, %d bytes, first %u", (unsigned)id,
                 (int)n, in[0]);
    } else {
        strcpy(value[1], sent == 0 ? "frame queued, nothing received" : "off or not ready");
    }
}

static void spi(void)
{
    const uint8_t out[4] = {0xA5, 0x5A, 0x12, 0x34};
    uint8_t in[4];

    if (kg_spi(out, in, sizeof out) != 0) {
        strcpy(value[2], "off");
        return;
    }
    snprintf(value[2], sizeof value[2], "sent A5 5A 12 34, got %02X %02X %02X %02X", in[0], in[1],
             in[2], in[3]);
}

static void i2c(void)
{
    uint8_t byte;
    int found = 0, at = 0;

    value[3][0] = '\0';
    for (uint32_t a = 0x08; a <= 0x77 && found < 8; a++) {
        if (kg_i2c(a, NULL, 0, &byte, 1) == 0) {
            at += snprintf(value[3] + at, sizeof value[3] - (size_t)at, "0x%02X ", (unsigned)a);
            found++;
        }
    }
    if (found == 0) {
        strcpy(value[3], "no device answered (or off)");
    }
}

static void pins(void)
{
    const int32_t mv = kg_adc_mv(0);

    if (mv < 0) {
        strcpy(value[4], "off");
    } else {
        snprintf(value[4], sizeof value[4], "%d.%03d V", (int)(mv / 1000), (int)(mv % 1000));
    }
    if (kg_gpio_read(0) < 0) {
        strcpy(value[5], "off");
    } else {
        snprintf(value[5], sizeof value[5], "D2=%d  D4=%d  D7=%d  D8=%d", (int)kg_gpio_read(0),
                 (int)kg_gpio_read(1), (int)kg_gpio_read(2), (int)kg_gpio_read(3));
    }
    strcpy(value[6], kg_pwm(0, 1000, 500) == 0 ? "1 kHz, half on" : "off");
}

static void ethernet(void)
{
    kg_net_t n;
    const int32_t r = kg_net_status(&n);

    if (r == KG_ERR_OFF) {
        strcpy(value[7], "off");
    } else if (r < 0) {
        strcpy(value[7], "did not start");
    } else if (n.state == KG_NET_NO_LINK) {
        strcpy(value[7], "no cable");
    } else if (n.state == KG_NET_LINK && (n.flags & KG_NET_UNMANAGED)) {
        strcpy(value[7], "waiting for an address (link not readable)");
    } else if (n.state == KG_NET_LINK) {
        snprintf(value[7], sizeof value[7], "%u Mbit/s, waiting for an address", (unsigned)n.speed_mbit);
    } else {
        snprintf(value[7], sizeof value[7], "%u.%u.%u.%u  %u Mbit/s %s", (unsigned)(n.ip & 255U),
                 (unsigned)((n.ip >> 8) & 255U), (unsigned)((n.ip >> 16) & 255U),
                 (unsigned)(n.ip >> 24), (unsigned)n.speed_mbit,
                 (n.flags & KG_NET_UNMANAGED) ? "assumed" : n.full ? "full" : "half");
    }
}

int pod_main(void)
{
    for (uint32_t count = 0;; count++) {
        serial();
        can(count);
        spi();
        if (count % 5 == 0) {
            i2c();
        }
        pins();
        ethernet();

        pg_background(PG_BLACK, PG_BLACK);
        for (int i = 0; i < ROWS; i++) {
            const int y = 6 + i * 53;
            pg_round(12, y, PG_W - 24, 48, 10, PG_CARD, PG_CARD, 255);
            pg_text(28, y + 12, 22, PG_GREY, names[i]);
            pg_text(200, y + 12, 22, strncmp(value[i], "off", 3) == 0 ? PG_GREY : PG_WHITE, value[i]);
        }
        pg_show();
        if (count == 2) {
            for (int i = 0; i < ROWS; i++) {
                char line[96];
                const int n = snprintf(line, sizeof line, "%s: %s", names[i], value[i]);
                (void)kg_log(line, (uint32_t)(n > 90 ? 90 : n));
            }
        }
        (void)pg_frame(1000);
    }
}
