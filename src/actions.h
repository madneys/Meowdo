#ifndef MEOWDO_ACTIONS_H
#define MEOWDO_ACTIONS_H

#include "types.h"

/* Insert a newly created task/note or recurring rule from a completed TaskForm */
bool actions_insert_form(AppState *app, const TaskForm *form,
                         const char *tag, bool pinned);

/* Individual user command functions */
void action_move_up(AppState *app);
void action_move_down(AppState *app);
void action_jump_top(AppState *app);
void action_jump_bottom(AppState *app);
void action_page_up(AppState *app, int step);
void action_page_down(AppState *app, int step);

void action_switch_view(AppState *app, ViewMode target);
void action_cycle_view(AppState *app, int delta);
void action_open_calendar(AppState *app);
void action_toggle_notes(AppState *app);
void action_toggle_expand_notes(AppState *app);

void action_create_item(AppState *app);
void action_read_selected(AppState *app);
void action_edit_selected(AppState *app);
void action_toggle_done(AppState *app);
void action_toggle_pin(AppState *app);
void action_set_tag(AppState *app);
void action_delete_selected(AppState *app);
void action_delete_all_in_view(AppState *app);

void action_search(AppState *app);
void action_clear_filters(AppState *app);
void action_filter_tag_index(AppState *app, int tag_idx);

/* Dispatch a single keypress and run the main interactive event loop */
void actions_dispatch_key(AppState *app, int key, int list_area);
void actions_run_loop(AppState *app);

#endif /* MEOWDO_ACTIONS_H */
