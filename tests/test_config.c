/* Host test: embrin.cfg copies, parsing and pin conflicts.
 * gcc -std=c11 -Ikernel/include -Ikernel/services/config tests/test_config.c
 *     kernel/services/config/config.c -o test && ./test */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "config.h"

static const port_driver_t drivers[] = {
    {"uart", "PJ8 PJ9", false}, {"pwm", "PF8 PJ7", false}, {"gpio", "PJ7 PJ0", false},
    {"mic", "PE2", true},       {"usb", "", true},
};
static int warnings, started;
static uint32_t uart_speed;
static uint8_t flash[2][256];

const port_driver_t *port_driver(uint32_t i) { return i < 5 ? &drivers[i] : NULL; }
bool port_driver_start(uint32_t i, uint32_t speed, bool loopback)
{
    started |= 1 << i;
    if (i == 0) {
        uart_speed = speed + loopback;
    }
    return true;
}
const uint8_t *port_config(uint32_t copy, uint32_t *size) { *size = sizeof flash[0]; return flash[copy]; }
void port_log(const char *line) { (void)line; }
static bool net_dhcp = true;
static uint32_t net_ip;
void port_net_configure(bool dhcp, uint32_t ip, uint32_t mask, uint32_t gateway, uint32_t dns)
{
    (void)mask; (void)gateway; (void)dns;
    net_dhcp = dhcp;
    net_ip = ip;
}
static char wifi_ssid[40], wifi_password[80];
void port_wifi_configure(const char *ssid, const char *password)
{
    strcpy(wifi_ssid, ssid);
    strcpy(wifi_password, password);
}
static int last_copy = -1;
bool port_config_write(uint32_t copy, const void *data, uint32_t size)
{
    if (size > sizeof flash[0]) {
        return false;
    }
    memset(flash[copy], 0xFF, sizeof flash[0]);
    memcpy(flash[copy], data, size);
    last_copy = (int)copy;
    return true;
}
static void warn(const char *line) { (void)line; warnings++; }

static void store(int copy, uint32_t sequence, const char *text)
{
    config_header_t h = {CONFIG_MAGIC, sequence, (uint32_t)strlen(text), 0};
    uint32_t crc = 0xFFFFFFFFU;
    for (const char *p = text; *p != '\0'; p++) {
        crc ^= (uint8_t)*p;
        for (int i = 0; i < 8; i++) {
            crc = (crc >> 1) ^ (0xEDB88320U & (0U - (crc & 1U)));
        }
    }
    h.crc32 = ~crc;
    memcpy(flash[copy], &h, sizeof h);
    memcpy(flash[copy] + sizeof h, text, h.length);
}

int main(void)
{
    config_t c;
    const char *text = "# comment\r\n[drivers]\r\nuart = on\r\nmic=off  # quiet\r\nwarp = on\r\n"
                       "pwm = maybe\n[uart]\nbaud = 9600\nloopback = yes\nnonsense\n[uart]\nspeed = fast";
    config_parse(&c, text, (uint32_t)strlen(text), warn);
    assert(c.on[0] && !c.on[1] && !c.on[3] && c.on[4]);
    assert(c.speed[0] == 9600 && c.loopback[0]);
    assert(warnings == 4); /* warp, maybe, nonsense, fast */
    config_parse(&c, NULL, 0, warn);
    assert(!c.on[0] && c.on[3] && c.on[4]);

    /* pwm is listed before gpio, so it keeps PJ7 (PIN-02). */
    warnings = 0;
    c.on[1] = c.on[2] = true;
    config_claim_pins(&c, warn);
    assert(c.on[1] && !c.on[2] && warnings == 1);

    const uint8_t *const copy[2] = {flash[0], flash[1]};
    const uint32_t size[2] = {sizeof flash[0], sizeof flash[1]};
    uint32_t length;
    memset(flash, 0xFF, sizeof flash);
    assert(config_newest(copy, size, &length) == NULL);
    assert(!config_start() && started == ((1 << 3) | (1 << 4)));
    store(0, 1, "[drivers]\nuart = on\n");
    store(1, 2, "[drivers]\nuart = on\n[uart]\nbaud = 1200\n");
    started = 0;
    assert(config_start() && uart_speed == 1200 && (started & 1));
    flash[1][20] ^= 1; /* the newer copy is damaged: the older one is used */
    assert(config_start() && uart_speed == 0);
    /* [ethernet]: a fixed address and its checks */
    {
        const char *net = "[ethernet]\ndhcp = no\nip = 192.168.1.20\nmask = 255.255.255.0\ngateway = 192.168.1.1\ndns = 1.1.1.1\n";
        warnings = 0;
        config_parse(&c, net, (uint32_t)strlen(net), warn);
        assert(!c.dhcp && c.ip == (192U | 168U << 8 | 1U << 16 | 20U << 24) && c.gateway == (192U | 168U << 8 | 1U << 16 | 1U << 24));
        assert(c.dns == (1U | 1U << 8 | 1U << 16 | 1U << 24) && warnings == 0);
        const char *bad = "[ethernet]\nip = 300.1.1.1\nmask = 1.2.3\n";
        config_parse(&c, bad, (uint32_t)strlen(bad), warn);
        assert(c.dhcp && c.ip == 0 && warnings == 2);
        config_parse(&c, NULL, 0, warn);
        assert(c.dhcp);
    }
    /* [wifi]: plain and quoted values; quotes keep spaces and '#'; a short password is refused */
    {
        const char *w = "[wifi]\nssid = \"My Home #2\"   # the router\npassword = \"a b#c d e f\"\n";
        warnings = 0;
        config_parse(&c, w, (uint32_t)strlen(w), warn);
        assert(strcmp(c.ssid, "My Home #2") == 0 && strcmp(c.password, "a b#c d e f") == 0 && warnings == 0);
        const char *w2 = "[wifi]\nssid = office  # comment\npassword = short\n";
        config_parse(&c, w2, (uint32_t)strlen(w2), warn);
        assert(strcmp(c.ssid, "office") == 0 && c.password[0] == '\0' && warnings == 1);
        const char *w3 = "[wifi]\nssid = \"012345678901234567890123456789012\"\n"; /* 33 characters */
        config_parse(&c, w3, (uint32_t)strlen(w3), warn);
        assert(c.ssid[0] == '\0' && warnings == 2);
        memset(flash, 0xFF, sizeof flash);
        store(0, 1, "[wifi]\nssid = lab\npassword = 12345678\n");
        (void)config_start();
        assert(strcmp(wifi_ssid, "lab") == 0 && strcmp(wifi_password, "12345678") == 0);
    }
    /* saving goes over the older copy with the next number, and reads back */
    {
        memset(flash, 0xFF, sizeof flash);
        store(0, 1, "[drivers]\nuart = on\n");
        store(1, 2, "[drivers]\nuart = off\n");
        assert(config_save("[drivers]\nmic = off\n", 20) && last_copy == 0);
        char back[64];
        const uint32_t n = config_read(back, sizeof back);
        assert(n == 20 && memcmp(back, "[drivers]\nmic = off\n", 20) == 0);
        assert(config_save("[drivers]\nuart = on\n", 20) && last_copy == 1); /* now copy 1 is the older */
        assert(config_read(back, sizeof back) == 20 && memcmp(back, "[drivers]\nuart = on\n", 20) == 0);
        assert(!config_save("x", 5000));
    }
    puts("config: all tests passed");
    return 0;
}
