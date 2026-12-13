#include "actions.h"
#include "date_utils.h"
#include "planner.h"
#include "ui.h"
#include "test_paths.h"
#include <locale.h>

static void queue_keys(const char *keys) {
    for (size_t i = strlen(keys); i > 0; i--) {
        assert(ungetch((unsigned char)keys[i - 1]) != ERR);
    }
}

static void test_preview_tag(void) {
    AppState *app = calloc(1, sizeof(*app));
    assert(app);
    init_test_paths(&app->paths);
    app->rules[app->rule_count++] = (RecurrenceRule){
        .id = 1, .type = RULE_DAILY, .enabled = true, .text = "Daily"
    };
    app->next_id = 2;
    action_switch_view(app, VIEW_DAYS);
    assert(app->vis_count && app->vis[0].kind == VIS_VIRTUAL_DATED);
    queue_keys("\033");
    action_set_tag(app);
    assert(app->dated_count == 0 && app->next_id == 2);
    queue_keys("work\r");
    action_set_tag(app);
    assert(app->dated_count == 1 && app->next_id == 3);
    assert(strcmp(app->dated[0].tag, "work") == 0);
    remove_test_files(&app->paths);
    free(app);
}

static void test_conversion_at_capacity(void) {
    AppState *app = calloc(1, sizeof(*app));
    assert(app);
    init_test_paths(&app->paths);
    Date today = date_today();
    app->dated[app->dated_count++] = (DatedTask){
        .id = 1, .scheduled_date = today, .origin_date = today, .text = "Keep me"
    };
    storage_save_dated(app);
    app->todo_count = MAX_TODOS;
    action_switch_view(app, VIEW_DAILY);
    queue_keys("\t\th\r"); /* Once on Date -> Simple Task */
    action_edit_selected(app);
    assert(app->dated_count == 1 && app->todo_count == MAX_TODOS);
    storage_load_dated(app);
    assert(app->dated_count == 1 && strcmp(app->dated[0].text, "Keep me") == 0);

    /* A preview converted into a one-off also needs a slot for its skip. */
    app->rules[app->rule_count++] = (RecurrenceRule){
        .id = 2, .type = RULE_DAILY, .enabled = true, .text = "Daily"
    };
    app->dated_count = MAX_DATED - 1;
    action_switch_view(app, VIEW_DAYS);
    action_move_down(app);
    assert(app->vis[app->sel].kind == VIS_VIRTUAL_DATED);
    queue_keys("\t\thh\r"); /* Every Day -> Once on Date */
    action_edit_selected(app);
    assert(app->dated_count == MAX_DATED - 1);
    assert(strcmp(app->smsg, "storage full!") == 0);
    remove_test_files(&app->paths);
    free(app);
}

static void test_date_jump_past_notes(void) {
    AppState *app = calloc(1, sizeof(*app));
    assert(app);
    Date today = date_today();
    Date tomorrow = date_add_days(today, 1);
    app->dated[app->dated_count++] = (DatedTask){
        .scheduled_date = today, .is_note = true, .text = "Today's note"
    };
    app->dated[app->dated_count++] = (DatedTask){
        .scheduled_date = tomorrow, .text = "Tomorrow's task"
    };
    app->show_notes[VIEW_DAYS] = true;
    action_switch_view(app, VIEW_DAYS);
    queue_keys("tomorrow\r");
    action_search(app);
    assert(app->sel == 1 && date_eq(app->vis[app->sel].date, tomorrow));
    free(app);
}

static void test_window_lifetime(void) {
    AppState *app = calloc(1, sizeof(*app));
    assert(app);
    UiWindows windows = {0};
    for (int cols = 60; cols <= 100; cols += 40) {
        Layout layout = ui_detect_layout(24, cols);
        assert(ui_alloc_windows(&windows, 24, cols, layout));
        assert(!windows.cel);
        app->celebrate = 1;
        ui_render_frame(&windows, app, 24, cols, layout);
        assert(windows.cel);
        app->celebrate = 0;
        ui_render_frame(&windows, app, 24, cols, layout);
        assert(!windows.cel);
    }
    ui_free_windows(&windows);
    free(app);
}

int main(void) {
    setlocale(LC_ALL, "C.UTF-8");
    assert(setenv("TERM", "meowdo-unknown-terminal", 1) == 0);
    assert(!ui_init_curses(true));
    assert(setenv("TERM", "dumb", 1) == 0);
    assert(!ui_init_curses(true));
    assert(setenv("TERM", "xterm-256color", 1) == 0);
    assert(ui_init_curses(true));
    test_preview_tag();
    test_conversion_at_capacity();
    test_date_jump_past_notes();
    test_window_lifetime();
    ui_shutdown_curses();
    fprintf(stderr, "[OK] terminal startup, preview edits, capacity and window cleanup\n");
    return 0;
}
