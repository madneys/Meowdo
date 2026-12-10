#ifndef MEOWDO_CALENDAR_H
#define MEOWDO_CALENDAR_H

#include "types.h"
#include <ncurses.h>

/* Draw display-only monthly calendar showing task counts next to each date.
 * Returns the number of vertical rows consumed. */
int  calendar_draw_display(WINDOW *win, int start_y, int start_x, int max_w,
                           const AppState *app);

/* Open the interactive calendar modal (invoked via 'c').
 * Returns true if view/selection/tasks changed. */
bool calendar_open_popup(AppState *app);

#endif /* MEOWDO_CALENDAR_H */
