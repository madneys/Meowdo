#ifndef MEOWDO_UI_H
#define MEOWDO_UI_H

#include "types.h"
#include <ncurses.h>

/* Custom ncurses key codes for modified Enter, Ctrl+V, and Bracketed Paste */
#define KEY_CTRL_ENTER          (KEY_MAX + 10)
#define KEY_CTRL_V              (KEY_MAX + 11)
#define KEY_BRACKET_PASTE_START (KEY_MAX + 12)
#define KEY_BRACKET_PASTE_END   (KEY_MAX + 13)

typedef struct {
    WINDOW *top;
    WINDOW *left;
    WINDOW *rite;
    WINDOW *sbar;
    WINDOW *cel;
} UiWindows;

/* Initialize and tear down ncurses screen + color pairs */
bool   ui_init_curses(bool utf8_ok);
void   ui_shutdown_curses(void);

/* Read text from system clipboard (Wayland/X11/macOS) or bracketed paste stream */
int    ui_read_clipboard(char *out, size_t out_size);
int    ui_read_bracketed_paste(WINDOW *win, char *out, size_t out_size);

/* Layout & window lifecycle */
Layout ui_detect_layout(int rows, int cols);
int    ui_left_pane_width(int cols);
bool   ui_alloc_windows(UiWindows *w, int rows, int cols, Layout layout);
void   ui_free_windows(UiWindows *w);

/* Bind active windows + state so popups can cleanly repaint background */
void   ui_set_context(UiWindows *w, AppState *app);
void   ui_repaint_background(void);

/* Complete frame render */
void   ui_render_frame(UiWindows *w, AppState *app, int rows, int cols, Layout layout);
void   ui_draw_toosmall(int rows, int cols);

#endif /* MEOWDO_UI_H */
