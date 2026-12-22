/* Embrin Home: swipeable pages of Pod icons, and the bar shown above a running Pod. */
#ifndef EMBRIN_HOME_H
#define EMBRIN_HOME_H

#include <stdbool.h>
#include <stdint.h>

#include "graphics.h"
#include "embrin/pod.h"

#define HOME_MAX_ICONS 32
#define HOME_PER_PAGE 8
#define HOME_BAR_HEIGHT 48
#define HOME_MENU (-2) /* home_input: the Menu button was tapped */

/* Gives Home its Pods: name and KPOD_ICON_SIDE square RGB565 icon of each. */
void home_set_pods(const char *const *names, const uint16_t *const *icons, int count);
/* Sets the line above the page dots and ignores the current touch until it is lifted. */
void home_open(const char *message);
/* Feeds the touch state and time to Home; returns the Pod that was tapped, HOME_MENU or -1. */
int home_input(bool down, int x, int y, uint32_t now_ms);
typedef enum {
    HOME_UNCHANGED,
    HOME_DRAWN,  /* show with gfx_present */
    HOME_MOVING, /* only the scrolling rows were drawn: gfx_flip is enough */
} home_frame_t;

/* Draws Home if it changed since the last call. */
home_frame_t home_draw(void);
/* The network symbol in the top bar: 0 hidden, 1 no address yet (grey), 2 address given (blue). */
void home_set_net(int state);
/* Boards with Wi-Fi: the Wi-Fi symbol instead, one of HOME_WIFI_* (-1 hides it). */
#define HOME_WIFI_OFF 0        /* no network, failed or no module: grey with a red cross */
#define HOME_WIFI_SEARCHING 1
#define HOME_WIFI_CONNECTING 2 /* joining or getting an address */
#define HOME_WIFI_WEAK 3       /* connected, by signal */
#define HOME_WIFI_MEDIUM 4
#define HOME_WIFI_STRONG 5
#define HOME_WIFI_W 34
#define HOME_WIFI_H 28
extern const uint16_t home_wifi_icons[6][HOME_WIFI_W * HOME_WIFI_H];
void home_set_wifi(int icon);
/* Shows or hides the USB badge in the top bar. */
void home_set_usb(bool attached);
/* The page being shown or moved to, from 0. */
int home_page(void);
/* Draws the bar over a running Pod and clears its area. */
void home_draw_pod_frame(const char *name);
/* True if (x, y) is the Home button of that bar. */
bool home_hit_button(int x, int y);
/* Gives the running Pod the whole screen, or draws its bar again; either way clears. */
void home_set_full(bool on, const char *name);
bool home_full(void);
/* Where the Home button is, whether or not it is drawn. */
bool home_hit_corner(int x, int y);
/* The part of the screen a Pod may draw on. */
gfx_rect_t home_pod_area(void);

#endif
