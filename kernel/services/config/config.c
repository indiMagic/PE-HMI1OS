#include "config.h"

#include <stdio.h>
#include <string.h>

static uint32_t crc32(const uint8_t *data, uint32_t len)
{
    uint32_t crc = 0xFFFFFFFFU;

    while (len--) {
        crc ^= *data++;
        for (int i = 0; i < 8; i++) {
            crc = (crc >> 1) ^ (0xEDB88320U & (0U - (crc & 1U)));
        }
    }
    return ~crc;
}

const char *config_newest(const uint8_t *const copy[2], const uint32_t size[2], uint32_t *length)
{
    const char *best = NULL;
    uint32_t sequence = 0;

    for (int i = 0; i < 2; i++) {
        config_header_t h;
        if (copy[i] == NULL || size[i] < sizeof h) {
            continue;
        }
        memcpy(&h, copy[i], sizeof h);
        if (h.magic != CONFIG_MAGIC || h.length > CONFIG_TEXT_MAX || h.length > size[i] - sizeof h ||
            crc32(copy[i] + sizeof h, h.length) != h.crc32) {
            continue;
        }
        if (best == NULL || h.sequence > sequence) {
            best = (const char *)copy[i] + sizeof h;
            sequence = h.sequence;
            *length = h.length;
        }
    }
    return best;
}

/* The next word of a line without its spaces; a '#' ends the line. */
static void trim(const char **from, const char **to)
{
    while (*from < *to && (**from == ' ' || **from == '\t')) {
        (*from)++;
    }
    while (*to > *from && ((*to)[-1] == ' ' || (*to)[-1] == '\t' || (*to)[-1] == '\r')) {
        (*to)--;
    }
}

static void copy_word(char *out, size_t room, const char *from, const char *to)
{
    trim(&from, &to);
    const size_t n = (size_t)(to - from) < room - 1U ? (size_t)(to - from) : room - 1U;
    memcpy(out, from, n);
    out[n] = '\0';
}

static int driver_index(const char *name)
{
    const port_driver_t *d;

    for (uint32_t i = 0; i < CONFIG_DRIVERS && (d = port_driver(i)) != NULL; i++) {
        if (strcmp(d->name, name) == 0) {
            return (int)i;
        }
    }
    return -1;
}

/* "a.b.c.d" into a word with the first number in the lowest byte. */
static bool address(const char *text, uint32_t *value)
{
    uint32_t word = 0;

    for (int part = 0; part < 4; part++) {
        uint32_t n = 0;
        int digits = 0;
        for (; *text >= '0' && *text <= '9'; text++, digits++) {
            n = n * 10U + (uint32_t)(*text - '0');
        }
        if (digits == 0 || digits > 3 || n > 255U || (part < 3 ? *text++ != '.' : *text != '\0')) {
            return false;
        }
        word |= n << (8 * part);
    }
    *value = word;
    return true;
}

static bool number(const char *text, uint32_t *value)
{
    uint32_t n = 0;

    if (*text == '\0') {
        return false;
    }
    for (; *text != '\0'; text++) {
        if (*text < '0' || *text > '9' || n > 100000000U) {
            return false;
        }
        n = n * 10U + (uint32_t)(*text - '0');
    }
    *value = n;
    return true;
}

/* Applies one "key = value" of a section; false if either is not understood. */
static bool apply(config_t *cfg, const char *section, const char *key, const char *value)
{
    const bool yes = strcmp(value, "on") == 0 || strcmp(value, "yes") == 0;
    const bool no = strcmp(value, "off") == 0 || strcmp(value, "no") == 0;

    if (strcmp(section, "drivers") == 0) {
        const int i = driver_index(key);
        if (i < 0 || (!yes && !no)) {
            return false;
        }
        cfg->on[i] = yes;
        return true;
    }
    if (strcmp(section, "ethernet") == 0) {
        if (strcmp(key, "dhcp") == 0 && (yes || no)) {
            cfg->dhcp = yes;
            return true;
        }
        if (strcmp(key, "ip") == 0) {
            return address(value, &cfg->ip);
        }
        if (strcmp(key, "mask") == 0) {
            return address(value, &cfg->mask);
        }
        if (strcmp(key, "gateway") == 0) {
            return address(value, &cfg->gateway);
        }
        if (strcmp(key, "dns") == 0) {
            return address(value, &cfg->dns);
        }
    }
    if (strcmp(section, "wifi") == 0) {
        if (strcmp(key, "ssid") == 0 && strlen(value) < sizeof cfg->ssid) {
            strcpy(cfg->ssid, value);
            return true;
        }
        if (strcmp(key, "password") == 0 && strlen(value) < sizeof cfg->password &&
            (value[0] == '\0' || strlen(value) >= 8U)) { /* WPA2: 8 to 63 characters */
            strcpy(cfg->password, value);
            return true;
        }
        return false;
    }
    const int i = driver_index(section); /* a section named after a driver holds its settings */
    if (i < 0) {
        return false;
    }
    if (strcmp(key, "speed") == 0 || strcmp(key, "baud") == 0) {
        return number(value, &cfg->speed[i]);
    }
    if (strcmp(key, "loopback") == 0 && (yes || no)) {
        cfg->loopback[i] = yes;
        return true;
    }
    return false;
}

void config_parse(config_t *cfg, const char *text, uint32_t length, config_warn_fn warn)
{
    char section[16] = "";
    const port_driver_t *d;

    memset(cfg, 0, sizeof *cfg);
    cfg->dhcp = true;
    for (uint32_t i = 0; i < CONFIG_DRIVERS && (d = port_driver(i)) != NULL; i++) {
        cfg->on[i] = d->default_on;
    }
    const char *end = text != NULL ? text + length : NULL;
    for (const char *line = text; text != NULL && line < end;) {
        const char *next = memchr(line, '\n', (size_t)(end - line));
        const char *stop = next != NULL ? next : end;
        /* key = "value": a value in double quotes is taken as written, with its spaces and any
         * '#' (Wi-Fi names and passwords); a comment may follow the closing quote. */
        const char *open = NULL, *close = NULL;
        const char *eq = memchr(line, '=', (size_t)(stop - line));
        if (eq != NULL && memchr(line, '#', (size_t)(eq - line)) == NULL) {
            const char *v = eq + 1;
            while (v < stop && (*v == ' ' || *v == '\t')) {
                v++;
            }
            if (v < stop && *v == '"') {
                open = v;
                close = memchr(open + 1, '"', (size_t)(stop - open - 1));
            }
        }
        const char *after = close != NULL ? close + 1 : line;
        const char *comment = memchr(after, '#', (size_t)(stop - after));
        const char *from = line, *to = comment != NULL ? comment : stop;

        line = next != NULL ? next + 1 : end;
        trim(&from, &to);
        if (from == to) {
            continue;
        }
        const char *equals = memchr(from, '=', (size_t)(to - from));
        if (*from == '[' && to[-1] == ']') {
            copy_word(section, sizeof section, from + 1, to - 1);
            continue;
        }
        char key[24] = "", value[72] = "", message[96];
        if (equals != NULL) {
            copy_word(key, sizeof key, from, equals);
            if (close != NULL) {
                const size_t n = (size_t)(close - open - 1);
                if (n >= sizeof value) {
                    equals = NULL; /* too long: reported below */
                } else {
                    memcpy(value, open + 1, n);
                    value[n] = '\0';
                }
            } else {
                copy_word(value, sizeof value, equals + 1, to);
            }
        }
        if (equals == NULL || !apply(cfg, section, key, value)) {
            if (strcmp(section, "wifi") == 0) { /* never a password in the log */
                snprintf(message, sizeof message, "embrin.cfg: ignored [wifi] %s (too long, too short or unknown)", key);
            } else {
                snprintf(message, sizeof message, "embrin.cfg: ignored [%s] %.*s", section,
                         (int)(to - from > 40 ? 40 : to - from), from);
            }
            warn(message);
        }
    }
}

/* True if the space-separated lists have a pin in common. */
static bool share_pin(const char *a, const char *b)
{
    while (*a != '\0') {
        const size_t n = strcspn(a, " ");
        for (const char *p = b; n != 0 && *p != '\0';) {
            const size_t m = strcspn(p, " ");
            if (m == n && memcmp(a, p, n) == 0) {
                return true;
            }
            p += m + (p[m] == ' ');
        }
        a += n + (a[n] == ' ');
    }
    return false;
}

void config_claim_pins(config_t *cfg, config_warn_fn warn)
{
    const port_driver_t *d;

    for (uint32_t i = 1; i < CONFIG_DRIVERS && (d = port_driver(i)) != NULL; i++) {
        for (uint32_t j = 0; j < i && cfg->on[i]; j++) {
            if (cfg->on[j] && share_pin(d->pins, port_driver(j)->pins)) {
                char message[96];
                snprintf(message, sizeof message, "Driver %s not started: %s uses its pins",
                         d->name, port_driver(j)->name);
                warn(message);
                cfg->on[i] = false;
            }
        }
    }
}

uint32_t config_record(uint8_t *out, uint32_t room, const char *text, uint32_t length, uint32_t sequence)
{
    config_header_t h = {CONFIG_MAGIC, sequence, length, 0};

    if (length > CONFIG_TEXT_MAX || room < sizeof h + length) {
        return 0;
    }
    h.crc32 = crc32((const uint8_t *)text, length);
    memcpy(out, &h, sizeof h);
    memcpy(out + sizeof h, text, length);
    return (uint32_t)sizeof h + length;
}

uint32_t config_read(char *out, uint32_t room)
{
    const uint8_t *copy[2];
    uint32_t size[2], length = 0;

    for (uint32_t i = 0; i < 2; i++) {
        copy[i] = port_config(i, &size[i]);
    }
    const char *text = config_newest(copy, size, &length);
    if (text == NULL) {
        return 0;
    }
    length = length < room ? length : room;
    memcpy(out, text, length);
    return length;
}

bool config_save(const char *text, uint32_t length)
{
    static uint8_t record[sizeof(config_header_t) + CONFIG_TEXT_MAX];
    uint32_t sequence[2] = {0, 0}, size;

    for (uint32_t i = 0; i < 2; i++) {
        const uint8_t *copy = port_config(i, &size);
        config_header_t h;
        const uint8_t *one[2] = {i == 0 ? copy : NULL, i == 1 ? copy : NULL};
        const uint32_t sizes[2] = {size, size};
        uint32_t len = 0;
        if (copy != NULL && config_newest(one, sizes, &len) != NULL) {
            memcpy(&h, copy, sizeof h);
            sequence[i] = h.sequence;
        }
    }
    const uint32_t target = sequence[0] <= sequence[1] ? 0U : 1U; /* the older copy; a bad one counts as 0 */
    const uint32_t next = (sequence[0] > sequence[1] ? sequence[0] : sequence[1]) + 1U;
    const uint32_t total = config_record(record, sizeof record, text, length, next);

    return total != 0 && port_config_write(target, record, total);
}

bool config_start(void)
{
    static config_t cfg;
    const uint8_t *copy[2];
    uint32_t size[2], length = 0;
    const port_driver_t *d;

    for (uint32_t i = 0; i < 2; i++) {
        copy[i] = port_config(i, &size[i]);
    }
    const char *text = config_newest(copy, size, &length);
    config_parse(&cfg, text, length, port_log);
    config_claim_pins(&cfg, port_log);
    port_net_configure(cfg.dhcp || cfg.ip == 0U, cfg.ip, cfg.mask, cfg.gateway, cfg.dns);
    port_wifi_configure(cfg.ssid, cfg.password);
    for (uint32_t i = 0; i < CONFIG_DRIVERS && (d = port_driver(i)) != NULL; i++) {
        char message[96];
        const bool ok = cfg.on[i] && port_driver_start(i, cfg.speed[i], cfg.loopback[i]);
        snprintf(message, sizeof message, "Driver %s: %s", d->name,
                 ok ? "on" : cfg.on[i] ? "failed to start" : "off");
        port_log(message);
    }
    return text != NULL;
}
