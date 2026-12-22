#include "home.h"

#include <string.h>

#include "embrin/port.h"

#define COLUMNS 4
#define ICON KPOD_ICON_SIDE
#define ICON_RADIUS 23
#define BUTTON_W 120

#define GRID_TOP 92 /* two rows sit midway between the title and the page dots */
#define ROW_HEIGHT 176
#define MESSAGE_Y 406
#define DOTS_Y 446

#define SLOP 14        /* a touch that moves less than this is a tap */
#define TURN 160       /* dragged this far, the page turns */
#define FLICK_SPEED 8  /* or moved this many pixels per 16 ms when lifted */

#define PAPER GFX_RGB(236, 236, 240) /* Home background */
#define INK   GFX_RGB(24, 24, 24)
#define GREY  GFX_RGB(110, 110, 116)
#define FAINT GFX_RGB(190, 190, 196)
#define WHITE GFX_RGB(255, 255, 255)
#define BAR   GFX_RGB(24, 24, 24)
#define LINK  GFX_RGB(10, 132, 255)

static const char *const *pod_names;
static const uint16_t *const *pod_icons;
static int pod_count, page;
static const char *note;

static struct {
    bool down, dragging, ignore;
    int start_x, start_y, last_x, speed;
    uint32_t last_ms;
} finger;

static int scroll; /* pixels the pages are moved left of page 0 */
static uint32_t animated_ms;
static bool changed; /* the icons moved */
static bool full;    /* everything must be drawn again */
static bool usb_badge; /* a USB drive is plugged in */
static int net_state;  /* 0 off, 1 searching for an address, 2 ready */

void home_set_net(int state)
{
    if (state != net_state) {
        net_state = state;
        full = true;
    }
}

void home_set_usb(bool attached)
{
    if (attached != usb_badge) {
        usb_badge = attached;
        full = true;
    }
}

static int screen_width(void)
{
    int width, height;
    gfx_size(&width, &height);
    return width;
}

static int pages(void)
{
    return pod_count > 0 ? (pod_count + HOME_PER_PAGE - 1) / HOME_PER_PAGE : 1;
}

static void centred(int cx, int y, const char *text, uint16_t color, int large)
{
    int len = (int)strlen(text);
    gfx_text(gfx_screen(), cx - gfx_text_width(text, len, large) / 2, y, text, len, color, large);
}

/* Top left corner of an icon when its page is the one on screen. */
static void icon_at(int slot, int *x, int *y)
{
    int cell = screen_width() / COLUMNS;
    *x = (slot % COLUMNS) * cell + (cell - ICON) / 2;
    *y = GRID_TOP + (slot / COLUMNS) * ROW_HEIGHT;
}

void home_set_pods(const char *const *names, const uint16_t *const *icons, int count)
{
    pod_names = names;
    pod_icons = icons;
    pod_count = count > HOME_MAX_ICONS ? HOME_MAX_ICONS : count;
    page = page < pages() ? page : pages() - 1;
    scroll = page * screen_width();
    full = true;
}

void home_open(const char *message)
{
    note = message;
    memset(&finger, 0, sizeof finger);
    finger.ignore = true;
    scroll = page * screen_width();
    full = true;
}

int home_page(void) { return page; }

static int tapped(int x, int y)
{
    if (y < GRID_TOP - 12 && x >= screen_width() - BUTTON_W) {
        return HOME_MENU;
    }
    for (int slot = 0; slot < HOME_PER_PAGE; slot++) {
        int index = page * HOME_PER_PAGE + slot, ix, iy;
        if (index >= pod_count) {
            break;
        }
        icon_at(slot, &ix, &iy);
        if (x >= ix - 24 && x < ix + ICON + 24 && y >= iy - 12 && y < iy + ICON + 36) {
            return index;
        }
    }
    return -1;
}

int home_input(bool down, int x, int y, uint32_t now_ms)
{
    const int width = screen_width();
    int launch = -1;

    if (finger.ignore) {
        finger.ignore = down;
        down = false;
    }
    if (down && !finger.down) {
        finger.down = true;
        finger.dragging = false;
        finger.start_x = finger.last_x = x;
        finger.start_y = y;
        finger.speed = 0;
        finger.last_ms = now_ms;
        /* Catching a moving page holds it where it is. */
        finger.start_x += scroll - page * width;
        finger.dragging = scroll != page * width;
    } else if (down) {
        uint32_t ms = now_ms - finger.last_ms;
        if (ms > 0) {
            finger.speed = (x - finger.last_x) * 16 / (int)ms;
            finger.last_x = x;
            finger.last_ms = now_ms;
        }
        int moved = x - finger.start_x;
        finger.dragging = finger.dragging || moved > SLOP || moved < -SLOP;
        if (finger.dragging) {
            int target = page * width - moved, end = (pages() - 1) * width;
            /* Past either end the pages follow at a third of the speed. */
            target = target < 0 ? target / 3 : target > end ? end + (target - end) / 3 : target;
            changed = changed || target != scroll;
            scroll = target;
        }
    } else if (finger.down) {
        finger.down = false;
        if (!finger.dragging) {
            launch = tapped(finger.last_x, finger.start_y);
        } else {
            int moved = scroll - page * width, before = page;
            if ((moved > TURN || finger.speed < -FLICK_SPEED) && moved > 0 && page < pages() - 1) {
                page++;
            } else if ((moved < -TURN || finger.speed > FLICK_SPEED) && moved < 0 && page > 0) {
                page--;
            }
            full = full || page != before; /* the dots move */
        }
    }
    if (!finger.down && scroll != page * width) {
        int left = page * width - scroll;
        /* Eases at the same speed however long a frame takes. */
        int ms = (int)(now_ms - animated_ms);
        ms = ms < 1 ? 1 : ms > 60 ? 60 : ms;
        int step = left * ms / (ms + 40);
        step = step != 0 ? step : left > 0 ? 1 : -1;
        scroll += step;
        changed = true;
    }
    animated_ms = now_ms;
    return launch;
}

home_frame_t home_draw(void)
{
    if (!changed && !full) {
        return HOME_UNCHANGED;
    }
    const gfx_rect_t screen = gfx_screen();
    const bool everything = full;
    changed = full = false;

    if (everything) {
        gfx_fill(screen, screen, PAPER);
        gfx_text(screen, 20, 12, "EmbrinOS", 8, INK, 0);
        /* The Menu button is an icon of three bars; the whole top right corner opens it. */
        for (int bar = 0; bar < 3; bar++) {
            gfx_fill(screen, (gfx_rect_t){screen.w - 52, 13 + bar * 10, 30, 4}, LINK);
        }
        if (net_state != 0) {
            /* Ethernet: a box on top joined to three below. Wi-Fi: three arcs over a dot. */
            static const char *const wired[11] = {
                "......#####......", "......#####......", "......#####......", "........#........",
                "........#........", "..#############..", "..#.....#.....#..", "..#.....#.....#..",
                ".###...###...###.", ".###...###...###.", ".###...###...###."};
            static const char *const wireless[11] = {
                ".....#######.....", "...###########...", ".####.......####.", "###...#####...###",
                "#...#########...#", "...###.....###...", "......#####......", ".....#######.....",
                ".................", ".......###.......", ".......###......."};
            const char *const *symbol = port_net_wireless() ? wireless : wired;
            const int scale = 2, left = screen.w - 52 - 24 - 23 * scale - 16 - 17 * scale, top = 12;
            const uint16_t colour = net_state == 2 ? LINK : GFX_RGB(160, 160, 170);
            for (int row = 0; row < 11; row++) {
                for (int col = 0; col < 17; col++) {
                    if (symbol[row][col] == '#') {
                        gfx_fill(screen, (gfx_rect_t){left + col * scale, top + row * scale, scale, scale}, colour);
                    }
                }
            }
        }
        if (usb_badge) { /* the USB symbol: a drive is plugged in, so the Menu can install from it */
            static const char *const symbol[9] = {
                "............###........", "........#######........", ".###....#...###...#....",
                "#####...#.........##...", "#######################", "#####.....#.......##...",
                ".###......#...#...#....", "..........######.......", "..............#........"};
            const int scale = 2, left = screen.w - 52 - 24 - 23 * scale, top = 13;
            for (int row = 0; row < 9; row++) {
                for (int col = 0; col < 23; col++) {
                    if (symbol[row][col] == '#') {
                        gfx_fill(screen, (gfx_rect_t){left + col * scale, top + row * scale, scale, scale}, LINK);
                    }
                }
            }
        }
    } else {
        /* While scrolling only the two rows of icons and names are repainted. */
        for (int row = 0; row < HOME_PER_PAGE / COLUMNS; row++) {
            gfx_fill(screen, (gfx_rect_t){0, GRID_TOP + row * ROW_HEIGHT, screen.w, ICON + 32},
                     PAPER);
        }
    }
    for (int i = 0; i < pod_count; i++) {
        int x, y;
        icon_at(i % HOME_PER_PAGE, &x, &y);
        x += (i / HOME_PER_PAGE) * screen.w - scroll;
        if (x + ICON + 60 <= 0 || x - 60 >= screen.w) {
            continue;
        }
        gfx_image_rounded(x, y, ICON, ICON, ICON_RADIUS, pod_icons[i]);
        centred(x + ICON / 2, y + ICON + 10, pod_names[i], INK, 0);
    }
    if (!everything) {
        /* The frame where the pages come to rest is kept in both buffers. */
        bool moving = finger.down || scroll != page * screen.w;
        return moving ? HOME_MOVING : HOME_DRAWN;
    }
    if (pod_count == 0) {
        centred(screen.w / 2, screen.h / 2, "No Pods stored", GREY, 1);
    }
    if (note != NULL) {
        centred(screen.w / 2, MESSAGE_Y, note, GREY, 0);
    }
    for (int i = 0; pages() > 1 && i < pages(); i++) {
        int x = screen.w / 2 + (2 * i - (pages() - 1)) * 10;
        uint16_t color = i == page ? INK : FAINT;
        gfx_fill(screen, (gfx_rect_t){x - 3, DOTS_Y, 6, 8}, color);
        gfx_fill(screen, (gfx_rect_t){x - 4, DOTS_Y + 1, 8, 6}, color);
    }
    return HOME_DRAWN;
}

static bool pod_full; /* the Pod has the whole screen */

void home_set_full(bool on, const char *name)
{
    if (on) {
        pod_full = true;
        gfx_fill(gfx_screen(), gfx_screen(), 0);
    } else {
        home_draw_pod_frame(name);
    }
}

bool home_full(void)
{
    return pod_full;
}

bool home_hit_corner(int x, int y)
{
    return x >= screen_width() - BUTTON_W && y < HOME_BAR_HEIGHT;
}

void home_draw_pod_frame(const char *name)
{
    gfx_rect_t screen = gfx_screen();

    pod_full = false;

    gfx_fill(screen, home_pod_area(), 0);
    gfx_fill(screen, (gfx_rect_t){0, 0, screen.w, HOME_BAR_HEIGHT}, BAR);
    centred(screen.w / 2, 11, name, WHITE, 1);
    gfx_text(screen, screen.w - 92, 11, "Home", 4, LINK, 1);
}

bool home_hit_button(int x, int y)
{
    return !pod_full && home_hit_corner(x, y);
}

gfx_rect_t home_pod_area(void)
{
    gfx_rect_t r = gfx_screen();
    if (!pod_full) {
        r.y = HOME_BAR_HEIGHT;
        r.h -= HOME_BAR_HEIGHT;
    }
    return r;
}
