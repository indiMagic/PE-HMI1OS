/* The Menu screen: remove installed Pods and install .kpod files from a card or drive
 * (IMP-02, IMP-03, SET-05). It runs only while no Pod does. */
#ifndef EMBRIN_MANAGE_H
#define EMBRIN_MANAGE_H

#include <stdbool.h>

/* Shows the menu. */
void manage_open(void);
/* Follows the finger: call often with its state. Lists scroll when dragged. Returns false when
 * the user leaves the menu. */
bool manage_touch(bool down, int x, int y);
/* Acts as a tap at x, y; returns false when the user leaves the menu. */
bool manage_tap(int x, int y);
/* Draws the screen if it changed. */
void manage_draw(void);

#endif
