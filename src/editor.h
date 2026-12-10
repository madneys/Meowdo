#ifndef MEOWDO_EDITOR_H
#define MEOWDO_EDITOR_H

#include "types.h"

/* Unified task & schedule editor (combines multiline UTF-8 text editing with
 * simple/dated/monthly/recurring schedule configuration in one window). */
bool popup_edit_task_form(const char *title, TaskForm *form,
                           const AppState *app);

/* Multiline-wrapped UTF-8 text input popup (used for search & tags). */
bool popup_edit_text(const char *title, const char *hint,
                     char *out, int maxlen, bool allow_empty);

/* Confirmation popup. If allow_enter is true, Enter or y confirms;
 * if allow_enter is false (mass delete), ONLY y confirms. */
bool popup_confirm(const char *title, const char *subtitle, bool allow_enter);

/* Keybindings reference popup */
void popup_show_help(void);

/* Scrollable read-only full-text viewer for long notes/tasks */
void popup_show_reader(const char *title, const char *meta, const char *text);

#endif /* MEOWDO_EDITOR_H */
