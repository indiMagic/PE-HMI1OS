/* Shows Home, runs the tapped Pod sandboxed and stops it when it ends, faults,
 * hangs or the Home button is tapped (KRN-05, HOME-04). */
#include <stdio.h>
#include <string.h>

#include "config.h"
#include "files.h"
#include "graphics.h"
#include "home.h"
#include "kgate.h"
#include "media.h"
#include "embrin/kernel.h"
#include "embrin/port.h"
#include "manage.h"
#include "os.h"
#include "splash.h"
#include "pod_image.h"

#define PRIORITY_POD 1
#define PRIORITY_HEARTBEAT 2
#define PRIORITY_SUPERVISOR 3
#define WATCHDOG_MS 5000U /* longest a Pod may run without making a call */

static os_task_t supervisor_task, heartbeat_task, pod_task;
static uint64_t supervisor_stack[1024], heartbeat_stack[128];

/* The one pending event from the Pod; the Pod cannot run until it is handled. */
static volatile struct {
    bool fault;
    uint32_t number, a0, a1;
    uint32_t *result;
    const char *kind;
    uint32_t address, pc;
} event;

void kernel_pod_syscall_isr(uint32_t number, uint32_t a0, uint32_t a1, uint32_t *result)
{
    event.fault = false;
    event.number = number;
    event.a0 = a0;
    event.a1 = a1;
    event.result = result;
    os_signal_from_isr(&supervisor_task);
}

void kernel_pod_fault_isr(const char *kind, uint32_t address, uint32_t pc)
{
    event.fault = true;
    event.kind = kind;
    event.address = address;
    event.pc = pc;
    os_signal_from_isr(&supervisor_task);
}

#define TICK_MS 20U /* input polling and screen refresh */
#define SPLASH_MS 2000U /* how long the logo is shown at start-up */
#define WAIT_MS 4U  /* wake-up resolution of a sleeping Pod */
#define FULL_HOLD_MS 2000U /* holding the corner closes a full screen Pod */
#define HOLD_MS 100U

/* Touch state in screen coordinates; "press" counts new touches. */
static struct {
    bool down;
    int x, y;
    uint32_t press;
    bool console;        /* held by a developer console command */
    uint32_t release_at; /* end of a console tap */
} touch;

static void press(int x, int y)
{
    touch.down = true;
    touch.x = x;
    touch.y = y;
    touch.press++;
}

/* Reads the touch screen and the developer console ("tap X Y", "down X Y", "up").
 * Returns true if a new touch began. */
static bool input_poll(void)
{
    static char line[24];
    static unsigned len;
    const uint32_t before = touch.press;
    uint16_t tx, ty;
    int c, x, y;

    while ((c = port_console_getc()) >= 0) {
        if (c != '\r' && c != '\n') {
            if (len < sizeof line - 1) {
                line[len++] = (char)c;
            }
            continue;
        }
        line[len] = '\0';
        len = 0;
        if (sscanf(line, "tap %d %d", &x, &y) == 2) {
            press(x, y);
            touch.console = true;
            touch.release_at = os_time_ms() + HOLD_MS;
        } else if (sscanf(line, "down %d %d", &x, &y) == 2) {
            if (!touch.down) {
                press(x, y);
            }
            touch.x = x;
            touch.y = y;
            touch.console = true;
            touch.release_at = os_time_ms() + 3600000U;
        } else if (strcmp(line, "up") == 0) {
            touch.release_at = os_time_ms();
        }
    }
    if (touch.console) {
        if ((int32_t)(os_time_ms() - touch.release_at) >= 0) {
            touch.console = touch.down = false;
        }
    } else if (port_touch_state(&tx, &ty)) {
        if (!touch.down) {
            press(tx, ty);
        }
        touch.x = tx;
        touch.y = ty;
    } else {
        touch.down = false;
    }
    return touch.press != before;
}

/* Set while the finger that started a Pod is still down. */
static bool launch_touch;

/* The touch state as the running Pod sees it: coordinates within its area. */
static uint32_t pod_touch(void)
{
    const gfx_rect_t area = home_pod_area();
    int x = touch.x - area.x, y = touch.y - area.y;
    launch_touch = launch_touch && touch.down;
    bool down = !launch_touch && touch.down && x >= 0 && y >= 0;

    return ((uint32_t)down << 31) | ((touch.press & 0x7FU) << 24) |
           ((uint32_t)(x > 0 ? x : 0) << 12) | (uint32_t)(y > 0 ? y : 0);
}

/* Defaults of the two optional port functions: a Pod runs where it is stored. */
/* Since interface 0.13: boards with Wi-Fi say so; Home shows the Wi-Fi symbol then. */
__attribute__((weak)) bool port_net_wireless(void) { return false; }
__attribute__((weak)) void port_wifi_configure(const char *ssid, const char *password) { (void)ssid; (void)password; }
__attribute__((weak)) bool port_wifi_scan(void) { return false; }
__attribute__((weak)) int32_t port_wifi_results(port_wifi_network_t *out, uint32_t max) { (void)out; (void)max; return -1; }
__attribute__((weak)) bool port_wifi_join(const char *ssid, const char *password) { (void)ssid; (void)password; return false; }
__attribute__((weak)) uint32_t port_wifi_state(char *ssid, uint32_t *signal)
{
    ssid[0] = '\0';
    *signal = 0;
    return PORT_WIFI_NO_MODULE;
}
/* Since interface 0.14: no fast read-only memory for Pods. */
__attribute__((weak)) uint8_t *port_pod_rom(uint32_t place, uint32_t stored_size) { (void)place; (void)stored_size; return NULL; }
__attribute__((weak)) bool port_pod_rom_current(uint32_t place, const uint8_t *image, uint32_t stored_size)
{
    (void)place; (void)image; (void)stored_size;
    return false;
}
__attribute__((weak)) bool port_pod_rom_write(uint32_t place, const uint8_t *code, uint32_t stored_size, const uint8_t *image)
{
    (void)place; (void)code; (void)stored_size; (void)image;
    return false;
}
__attribute__((weak)) uint32_t port_pod_link(const uint8_t *image) { return (uint32_t)(uintptr_t)image; }
__attribute__((weak)) const uint8_t *port_pod_exec(const uint8_t *image, uint32_t size)
{
    (void)size;
    return image;
}
__attribute__((weak)) uint32_t port_pod_fast(uint32_t stored_size, uint32_t ram_size, uint8_t **base)
{
    (void)stored_size;
    (void)ram_size;
    *base = NULL;
    return 0;
}

/* Checks the image in a flash place; NULL if it can be launched. */
static const char *stored_pod_error(uint32_t index, const uint8_t **image, kpod_header_t *h)
{
    uint8_t *ram;
    uint32_t ram_size, room;

    port_pod_memory(&ram, &ram_size);
    *image = port_pod_store(index, &room);
    if (*image == NULL) {
        return "no flash";
    }
    memcpy(h, *image, sizeof *h);
    if (h->magic != KPOD_MAGIC) {
        return "empty";
    }
    uint32_t block, whole;
    const uint8_t *first = port_pod_store(0, &whole);
    (void)port_pod_store(port_pod_store_count() - 1U, &block);
    const kpod_limits_t limits = {port_pod_link(*image), room, (uint32_t)(uintptr_t)ram,
                                  ram_size, port_pod_arch(),
                                  block, (uint32_t)(*image - first)};
    return kpod_check(*image, &limits);
}

/* Why the last Pod was stopped, shown on Home; empty after a normal end (HOME-04). */
static char notice[96];

static void run_pod(uint32_t index)
{
    char name[KPOD_NAME_LEN];
    char line[128];
    kpod_header_t h;
    const uint8_t *image;
    uint8_t *ram;
    uint32_t ram_room;

    port_pod_memory(&ram, &ram_room);
    if (stored_pod_error(index, &image, &h) != NULL) {
        return;
    }
    memcpy(name, h.name, sizeof name);
    notice[0] = '\0';
    /* The whole area, not only this Pod's share: nothing of any earlier run is left. */
    memset(ram, 0, ram_room);
    /* A small Pod may run from a faster place the board offers: it is copied there with its
     * address table and moved (relocated). Otherwise the code stays in flash, or the board copies
     * it to where it runs. */
    uint32_t room;
    (void)port_pod_store(index, &room);
    const uint32_t stored = kpod_stored_size(image, room);
    uint8_t *fast = NULL, *offered = NULL; /* "offered" counts only when the room is large enough */
    if (stored > h.image_size && port_pod_fast(stored, h.ram_size, &offered) >= stored && offered != NULL) {
        fast = offered;
        memcpy(fast, image, stored);
        if (kpod_relocate(fast, stored, (uint32_t)(uintptr_t)fast) == NULL) {
            image = fast;
            memcpy(&h, image, sizeof h); /* the entry point moved with the code */
        } else {
            memset(fast, 0, stored);
            fast = NULL;
        }
    }
    /* A larger Pod may run from fast read-only memory the board keeps it in (internal flash): it
     * is moved for that address in the staging memory and written there once; later starts find
     * it ready. */
    bool rom = false;
    uint8_t *rom_at = fast == NULL && stored > h.image_size ? port_pod_rom(index, stored) : NULL;
    if (rom_at != NULL) {
        rom = port_pod_rom_current(index, image, stored);
        uint8_t *staging;
        uint32_t staging_size;
        port_staging(&staging, &staging_size);
        if (!rom && stored <= staging_size) {
            home_draw_pod_frame(name);
            gfx_present();
            memcpy(staging, image, stored);
            rom = kpod_relocate(staging, stored, (uint32_t)(uintptr_t)rom_at) == NULL &&
                  port_pod_rom_write(index, staging, stored, image);
        }
        if (rom) {
            image = rom_at;
            memcpy(&h, image, sizeof h); /* the entry point moved with the code */
        }
    }
    if (fast == NULL && !rom) {
        image = port_pod_exec(image, h.image_size);
    }
    snprintf(line, sizeof line, "Pod '%s': %lu bytes stored, %lu of code, fast %d, flash place %p (%s)", name,
             (unsigned long)stored, (unsigned long)h.image_size, fast != NULL, (void *)rom_at,
             rom ? "ready" : "not used");
    port_log(line);
    if (image == NULL) {
        port_log("Pod could not be loaded");
        return;
    }
    const uint32_t ram_given = port_pod_protect(image, h.image_size, h.ram_size);
    uint8_t *frame;
    uint32_t frame_size;
    port_pod_frame(&frame, &frame_size);
    memset(frame, 0, frame_size);
    static uint32_t touch_word;
    static uint32_t big_open; /* 0 until the Pod asks for the large memory */
    uint8_t *big;
    uint32_t big_size;
    port_pod_big(&big, &big_size);
    big_open = 0;
    launch_touch = true; /* the tap that started the Pod is not its own */
    touch_word = pod_touch();
    const kgate_pod_t pod = {name,  image,      h.image_size, ram, ram_given,
                             frame, frame_size, &touch_word, big, big_size, &big_open};

    snprintf(line, sizeof line, "Starting Pod '%s': code at 0x%08lX, %lu bytes of RAM", name,
             (unsigned long)(uintptr_t)image, (unsigned long)ram_given);
    port_log(line);
    home_draw_pod_frame(name);
    gfx_present();

    os_signal_clear();
    port_pod_task(&pod_task);
    os_task_create(&pod_task, "pod", (void (*)(void *))(uintptr_t)h.entry,
                   ram, h.stack_size, PRIORITY_POD);

    uint32_t last_run = os_time_ms();
    uint32_t wake_at = 0, last_frame = last_run;
    bool sleeping = false;
    uint32_t held_since = last_run;

    for (;;) {
        if (os_signal_wait(sleeping ? WAIT_MS : TICK_MS)) {
            os_task_suspend(&pod_task);
            if (event.fault) {
                snprintf(line, sizeof line, "Pod '%s' stopped: %s at address 0x%08lX, pc 0x%08lX",
                         name, event.kind, (unsigned long)event.address, (unsigned long)event.pc);
                port_log(line);
                snprintf(notice, sizeof notice, "%.31s was stopped: %s", name, event.kind);
                files_log(line);
                break;
            }
            uint32_t result, sleep_ms = 0;
            kgate_action_t action = kgate_call(&pod, event.number, event.a0, event.a1, &result,
                                               &sleep_ms);
            if (action == KGATE_END) {
                break;
            }
            *event.result = result;
            if (action == KGATE_SLEEP) {
                sleeping = true;
                wake_at = os_time_ms() + sleep_ms;
            } else {
                last_run = os_time_ms();
                os_task_resume(&pod_task);
            }
        }

        uint32_t now = os_time_ms();
        if (sleeping && (int32_t)(now - wake_at) >= 0) {
            sleeping = false;
            last_run = now;
            os_task_resume(&pod_task);
        } else if (!sleeping && now - last_run > WATCHDOG_MS) {
            snprintf(line, sizeof line, "Pod '%s' stopped: no response for %u ms", name,
                     (unsigned)WATCHDOG_MS);
            port_log(line);
            snprintf(notice, sizeof notice, "%.31s was stopped: it did not respond", name);
            files_log(line);
            break;
        }
        if (now - last_frame >= TICK_MS) {
            last_frame = now;
            bool pressed = input_poll();
            touch_word = pod_touch();
            if (pressed && home_hit_button(touch.x, touch.y)) {
                snprintf(line, sizeof line, "Pod '%s' closed with the Home button", name);
                port_log(line);
                break;
            }
            /* Without the bar there is no button: holding its corner closes the Pod. */
            if (!home_full() || !touch.down || !home_hit_corner(touch.x, touch.y)) {
                held_since = now;
            } else if (now - held_since >= FULL_HOLD_MS) {
                snprintf(line, sizeof line, "Pod '%s' closed by holding the corner", name);
                port_log(line);
                break;
            }
            gfx_present();
        }
    }

    os_task_delete(&pod_task);
    port_pod_task(NULL);
    port_sensors_stop();
    port_io_stop();
    port_audio_stop();
    port_net_stop();
    media_close();
    (void)port_pod_protect(NULL, 0, 0);
    /* Nothing of the Pod's stack, variables or heap outlives it. */
    memset(ram, 0, ram_room);
    memset(frame, 0, frame_size);
    if (big_open != 0) {
        memset(big, 0, big_open);
    }
    snprintf(line, sizeof line, "Pod '%s': %lu bytes of RAM and %lu of frame erased", name,
             (unsigned long)ram_room, (unsigned long)frame_size);
    port_log(line);
}

/* Reads the flash and lists the Pods on Home. Flash only changes while no Pod runs. */
static uint16_t icon_place[HOME_MAX_ICONS]; /* the first block of the Pod behind each icon */

static void load_home(void)
{
    static const char *names[HOME_MAX_ICONS];
    static const uint16_t *icons[HOME_MAX_ICONS];
    const uint32_t count = port_pod_store_count();
    uint32_t shown = 0, block = 0;

    if (count > 0) {
        (void)port_pod_store(count - 1U, &block);
    }
    for (uint32_t i = 0; i < count && shown < HOME_MAX_ICONS;) {
        kpod_header_t h;
        const uint8_t *image;
        const char *error = stored_pod_error(i, &image, &h);
        uint32_t room;
        (void)port_pod_store(i, &room);
        char line[128];
        if (error == NULL) {
            names[shown] = ((const kpod_header_t *)(const void *)image)->name;
            icons[shown] = (const uint16_t *)(const void *)(image + h.icon_offset);
            icon_place[shown] = (uint16_t)i;
            shown++;
            snprintf(line, sizeof line, "Home: '%.31s' at block %lu, %lu KB", h.name,
                     (unsigned long)i, (unsigned long)(h.image_size + 1023U) / 1024U);
            port_log(line);
            i += kpod_span(kpod_stored_size(image, room), block) / block; /* not another Pod */
            continue;
        }
        if (strcmp(error, "empty") != 0) {
            snprintf(line, sizeof line, "Block %lu rejected: %s", (unsigned long)i, error);
            port_log(line);
        }
        i++;
    }
    home_set_pods(names, icons, (int)shown);
}

static void show_home(void)
{
    home_open(notice[0] != '\0' ? notice : NULL);
    (void)home_draw();
    gfx_present();
}

/* The Menu screen: install and uninstall. No Pod runs while the flash is written. */
static void run_manage(void)
{
    port_log("Menu opened");
    manage_open();
    for (;;) {
        (void)input_poll();
        if (!manage_touch(touch.down, touch.x, touch.y)) {
            break;
        }
        manage_draw();
        os_sleep_ms(TICK_MS);
    }
    notice[0] = '\0';
    files_reset(); /* the Menu may have erased the flash under it */
    load_home();
}

static void supervisor(void *arg)
{
    (void)arg;
    splash_draw(); /* the logo comes first, and stays while the rest starts */
    gfx_present();
    const uint32_t shown = os_time_ms();
    if (!config_start()) { /* CFG-05 */
        snprintf(notice, sizeof notice, "No settings file: using the defaults");
    }
    load_home();
    while (os_time_ms() - shown < SPLASH_MS) {
        os_sleep_ms(TICK_MS);
    }
    show_home();
    port_log("Kernel running; Home is shown");
    files_log("EmbrinOS started");

    for (;;) {
        char text[48];
        if (input_poll()) {
            snprintf(text, sizeof text, "Touch at %d, %d", touch.x, touch.y);
            port_log(text);
        }
        static uint32_t usb_checked;
        if (os_time_ms() - usb_checked > 15U) { /* the USB library moves one step per call */
            usb_checked = os_time_ms();
            home_set_usb(port_usb_attached(true));
            port_net_t net;
            if (port_net_wireless()) {
                char ssid[33];
                uint32_t signal;
                const uint32_t st = port_wifi_state(ssid, &signal);
                home_set_wifi(st == PORT_WIFI_CONNECTED ? (signal < 35U ? HOME_WIFI_WEAK : signal < 65U ? HOME_WIFI_MEDIUM : HOME_WIFI_STRONG)
                              : st == PORT_WIFI_SEARCHING ? HOME_WIFI_SEARCHING
                              : (st == PORT_WIFI_CONNECTING || st == PORT_WIFI_ADDRESS) ? HOME_WIFI_CONNECTING
                                                                                     : HOME_WIFI_OFF);
                if (port_net_enabled()) {
                    (void)port_net_status(&net); /* starts the driver, as Ethernet does */
                }
            } else {
                home_set_net(!port_net_enabled() ? 0 : port_net_status(&net) && net.state == PORT_NET_READY ? 2 : 1);
            }
        }
        const int page = home_page();
        int icon = home_input(touch.down, touch.x, touch.y, os_time_ms());
        if (home_page() != page) {
            snprintf(text, sizeof text, "Home: page %d", home_page() + 1);
            port_log(text);
        }
        if (icon >= 0) {
            (void)port_usb_attached(false); /* the Pod or the Menu may use the port */
            port_net_stop(); /* the Pod starts the network itself, as before */
            run_pod(icon_place[icon]);
            show_home();
        } else if (icon == HOME_MENU) { /* the Menu goes on with the USB port as Home has it */
            port_net_stop(); /* no network traffic while the flash is written */
            run_manage();
            show_home();
        }
        /* While Home moves, frames follow each other; the display update sets the pace. */
        const home_frame_t frame = icon == -1 ? home_draw() : HOME_UNCHANGED;
        if (frame == HOME_MOVING) {
            gfx_flip();
        } else if (frame == HOME_DRAWN) {
            gfx_present();
        }
        os_sleep_ms(frame != HOME_UNCHANGED ? 1U : TICK_MS);
    }
}

static void heartbeat(void *arg)
{
    (void)arg;
    for (;;) {
        port_heartbeat();
        os_sleep_ms(500);
    }
}

_Noreturn void kernel_start(void)
{
    os_task_create(&supervisor_task, "supervisor", supervisor, supervisor_stack,
                   sizeof supervisor_stack, PRIORITY_SUPERVISOR);
    os_task_create(&heartbeat_task, "heartbeat", heartbeat, heartbeat_stack,
                   sizeof heartbeat_stack, PRIORITY_HEARTBEAT);
    os_start();
}
