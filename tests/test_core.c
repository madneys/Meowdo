#include "types.h"
#include "date_utils.h"
#include "planner.h"
#include "storage.h"
#include "textbuf.h"
#include "utf8.h"
#include "test_paths.h"
#include <assert.h>
#include <limits.h>
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void test_dates(void) {
    /* 2026-11-23 is Monday (0) */
    Date mon = date_make(2026, 11, 23);
    assert(date_is_valid(mon));
    assert(date_weekday(mon) == 0);
    assert(date_weekday(date_make(2026, 11, 29)) == 6);

    assert(date_is_leap_year(2024) == true);
    assert(date_is_leap_year(2026) == false);
    assert(date_is_leap_year(2000) == true);
    assert(date_is_leap_year(1900) == false);

    Date d = date_add_days(date_make(2026, 11, 29), 3);
    assert(date_eq(d, date_make(2026, 12, 2)));
    assert(date_days_between(mon, d) == 9);

    Date mclamp = date_add_months(date_make(2026, 1, 31), 1);
    assert(date_eq(mclamp, date_make(2026, 2, 28)));

    Date parsed;
    assert(date_from_iso("2026-11-23", &parsed) && date_eq(parsed, mon));
    assert(date_from_iso("23.11.2026", &parsed) && date_eq(parsed, mon));

    /* ISO-8601 week numbers (Mon-based; week 1 contains first Thursday) */
    assert(date_iso_week(date_make(2026, 1, 1)) == 1);
    assert(date_iso_week(mon) == 48);
    assert(date_iso_week(date_make(2026, 11, 29)) == 48); /* Sunday of same ISO week */
    assert(date_iso_week(date_make(2026, 11, 30)) == 49);
    assert(date_iso_week(date_make(2025, 12, 29)) == 1);  /* belongs to ISO year 2026 */
    assert(date_iso_week(date_make(2027, 1, 1)) == 53);   /* still ISO week 53 of 2026 */
    assert(date_iso_week(date_make(2020, 12, 31)) == 53);
    assert(date_iso_week(date_make(2021, 1, 1)) == 53);
    assert(date_iso_week(date_make(2019, 12, 30)) == 1);
    assert(date_iso_week(date_make(2024, 12, 30)) == 1);
    printf("[OK] date_utils tests passed\n");
}

static void test_textbuf_utf8_and_arrows(void) {
    char buf[256] = "Купить молоко";
    TextBuf tb;
    textbuf_init(&tb, buf, sizeof(buf));

    /* Move left 6 characters (past "молоко") */
    for (int i = 0; i < 6; i++) {
        textbuf_move_left(&tb, 40);
    }
    const char *ins = "свежее ";
    assert(textbuf_insert_bytes(&tb, ins, (int)strlen(ins), 40));
    assert(strcmp(buf, "Купить свежее молоко") == 0);

    /* Delete "свежее " via Backspace 7 times */
    for (int i = 0; i < 7; i++) {
        assert(textbuf_backspace(&tb, 40));
    }
    assert(strcmp(buf, "Купить молоко") == 0);

    /* Forward Delete ('м') */
    assert(textbuf_delete_at(&tb, 40));
    assert(strcmp(buf, "Купить олоко") == 0);

    /* Test 2D Up/Down navigation across wrapped lines (field_w = 5) */
    char wbuf[64] = "abcdefgh";
    textbuf_init(&tb, wbuf, sizeof(wbuf));
    int r = -1, c = -1;
    textbuf_pos_to_rc(&tb, 5, &r, &c);
    assert(r == 1 && c == 3); /* "abcde" on row 0, "fgh" on row 1, cursor at col 3 */

    textbuf_move_left(&tb, 5); /* at 'h' -> row 1, col 2 */
    textbuf_pos_to_rc(&tb, 5, &r, &c);
    assert(r == 1 && c == 2);

    textbuf_move_up(&tb, 5);   /* should move to 'c' on row 0, col 2! */
    textbuf_pos_to_rc(&tb, 5, &r, &c);
    assert(r == 0 && c == 2);
    assert(tb.buf[tb.cursor] == 'c');

    textbuf_move_down(&tb, 5); /* back to 'h' on row 1, col 2! */
    textbuf_pos_to_rc(&tb, 5, &r, &c);
    assert(r == 1 && c == 2);
    assert(tb.buf[tb.cursor] == 'h');

    textbuf_move_home(&tb, 5); /* start of row 1 ('f') */
    assert(tb.buf[tb.cursor] == 'f');
    textbuf_move_home(&tb, 5); /* pressing Home again jumps to byte 0 ('a') */
    assert(tb.cursor == 0);

    textbuf_move_end(&tb, 5);  /* end of row 0 ('e') */
    assert(tb.buf[tb.cursor] == 'e');
    textbuf_move_end(&tb, 5);  /* pressing End again jumps to end of text */
    assert(tb.cursor == tb.len);

    /* Multi-line explicit '\n' (Ctrl+Enter) + indentation + blank lines */
    char mlbuf[256] = "";
    textbuf_init(&tb, mlbuf, sizeof(mlbuf));
    textbuf_insert_bytes(&tb, "Заголовок", 18, 40);
    assert(textbuf_insert_newline(&tb, 40));
    assert(textbuf_insert_newline(&tb, 40)); /* blank line */
    textbuf_insert_bytes(&tb, "    Отступ", 16, 40);
    textbuf_pos_to_rc(&tb, 40, &r, &c);
    assert(r == 2 && c == 10);

    textbuf_move_up(&tb, 40); /* up onto blank line (row 1, col 0) */
    textbuf_pos_to_rc(&tb, 40, &r, &c);
    assert(r == 1 && c == 0);

    textbuf_move_up(&tb, 40); /* up onto row 0, preserving pref_col clamped to 9 ('Заголовок') */
    textbuf_pos_to_rc(&tb, 40, &r, &c);
    assert(r == 0 && c == 9);

    textbuf_move_down(&tb, 40);
    textbuf_move_down(&tb, 40); /* back to row 2, col 10! */
    textbuf_pos_to_rc(&tb, 40, &r, &c);
    assert(r == 2 && c == 10);

    /* utf8_wrap_spans honors explicit '\n', blank lines, and leading spaces */
    Utf8Span mspans[16];
    int mn = utf8_wrap_spans(mlbuf, 40, mspans, 16);
    assert(mn == 3);
    assert(mspans[0].len == 18);
    assert(mspans[1].len == 0);
    assert(mspans[2].len == 16);
    assert(memcmp(mlbuf + mspans[2].start, "    Отступ", 16) == 0);

    /* Single-line truncation converts '\n' to ' ' cleanly */
    char one_line[128];
    utf8_trunc_to_width("Line1\nLine2", one_line, sizeof(one_line), 40);
    assert(strcmp(one_line, "Line1 Line2") == 0);

    /* Paste sanitization: CRLF -> LF, Tab -> 4 spaces, and UTF-8 boundary safe truncation */
    char pbuf[64] = "";
    textbuf_init(&tb, pbuf, sizeof(pbuf));
    assert(textbuf_insert_paste(&tb, "Строка 1\r\n\tОтступ", 29, 40, true));
    assert(strcmp(pbuf, "Строка 1\n    Отступ") == 0);

    char sbuf[13] = ""; /* 12 usable bytes -> fits exactly 6 two-byte Cyrillic chars! */
    textbuf_init(&tb, sbuf, sizeof(sbuf));
    assert(textbuf_insert_paste(&tb, "ПриветМир", 18, 40, false));
    assert(strcmp(sbuf, "Привет") == 0); /* cleanly truncated at UTF-8 codepoint! */
    assert(!textbuf_insert_bytes(&tb, "x", INT_MAX, 40));
    assert(tb.cursor == 12 && tb.len == 12 && strcmp(sbuf, "Привет") == 0);

    printf("[OK] textbuf UTF-8 & 2D arrow navigation tests passed\n");
}

static void test_planner_carryover_and_advance_done(void) {
    AppState *app = calloc(1, sizeof(AppState));
    assert(app != NULL);
    init_test_paths(&app->paths);
    app->next_id = 1;

    /* Create 4 recurring rules: Daily, Mon+Fri, 31st of month (clamped), Feb 29 yearly */
    RecurrenceRule r_daily = {
        .id = planner_next_id(app), .enabled = true, .type = RULE_DAILY,
        .tag = "habit", .text = "Morning stretch"
    };
    RecurrenceRule r_mon_fri = {
        .id = planner_next_id(app), .enabled = true, .type = RULE_WEEKDAYS,
        .weekday_mask = (1U << 0) | (1U << 4), /* Mon & Fri */
        .week_parity = WEEK_PARITY_EVEN,       /* only even ISO weeks */
        .tag = "study", .text = "CS Project"
    };
    RecurrenceRule r_m31 = {
        .id = planner_next_id(app), .enabled = true, .type = RULE_MONTH_DAY,
        .day = 31, .clamp_short_month = true,
        .tag = "bills", .text = "Monthly report"
    };
    RecurrenceRule r_feb29 = {
        .id = planner_next_id(app), .enabled = true, .type = RULE_YEAR_DAY,
        .month = 2, .day = 29, .clamp_short_month = true,
        .tag = "bday", .text = "Leap birthday"
    };

    assert(planner_rule_matches_date(&r_m31, date_make(2026, 2, 28)) == true);
    assert(planner_rule_matches_date(&r_m31, date_make(2026, 11, 30)) == true);
    assert(planner_rule_matches_date(&r_feb29, date_make(2026, 2, 28)) == true);
    assert(planner_rule_matches_date(&r_feb29, date_make(2024, 2, 28)) == false);
    assert(planner_rule_matches_date(&r_feb29, date_make(2024, 2, 29)) == true);

    /* Even/odd ISO week parity for Days of Week rules */
    RecurrenceRule r_odd_mon = {
        .id = 99, .enabled = true, .type = RULE_WEEKDAYS,
        .weekday_mask = (1U << 0), .week_parity = WEEK_PARITY_ODD,
        .tag = "alt", .text = "Odd-week Monday"
    };
    assert(planner_rule_matches_date(&r_odd_mon, date_make(2026, 11, 23)) == false); /* wk48 even */
    assert(planner_rule_matches_date(&r_odd_mon, date_make(2026, 11, 30)) == true);  /* wk49 odd */
    assert(planner_rule_matches_date(&r_odd_mon, date_make(2026, 12, 7))  == false); /* wk50 even */
    assert(planner_rule_matches_date(&r_odd_mon, date_make(2026, 12, 14)) == true);  /* wk51 odd */
    assert(planner_rule_matches_date(&r_odd_mon, date_make(2026, 11, 24)) == false); /* right parity, wrong day */
    assert(planner_rule_matches_date(&r_mon_fri, date_make(2026, 11, 23)) == true);  /* Mon wk48 even */
    assert(planner_rule_matches_date(&r_mon_fri, date_make(2026, 11, 27)) == true);  /* Fri wk48 even */
    assert(planner_rule_matches_date(&r_mon_fri, date_make(2026, 11, 30)) == false); /* Mon wk49 odd */
    assert(planner_rule_matches_date(&r_mon_fri, date_make(2026, 12, 4))  == false); /* Fri wk49 odd */
    assert(planner_rule_matches_date(&r_mon_fri, date_make(2026, 12, 7))  == true);  /* Mon wk50 even */

    char sbuf[64];
    planner_format_rule_sched(&r_mon_fri, sbuf, sizeof(sbuf));
    assert(strcmp(sbuf, "Mon,Fri (even weeks)") == 0);
    planner_format_rule_sched(&r_odd_mon, sbuf, sizeof(sbuf));
    assert(strcmp(sbuf, "Mon (odd weeks)") == 0);
    r_odd_mon.week_parity = WEEK_PARITY_ANY;
    planner_format_rule_sched(&r_odd_mon, sbuf, sizeof(sbuf));
    assert(strcmp(sbuf, "Mon") == 0);

    app->rules[app->rule_count++] = r_daily;
    app->rules[app->rule_count++] = r_mon_fri;
    app->rules[app->rule_count++] = r_m31;
    app->rules[app->rule_count++] = r_feb29;

    /* Sync on Monday 2026-11-23 */
    Date d_mon = date_make(2026, 11, 23);
    app->last_sync_date = d_mon;
    planner_sync_to_date(app, d_mon);

    /* Both Daily and Mon+Fri should materialize on Monday */
    assert(app->dated_count == 2);

    /* Complete "Morning stretch" on Monday, leave "CS Project" unfinished! */
    for (int i = 0; i < app->dated_count; i++) {
        if (app->dated[i].rule_id == r_daily.id) {
            app->dated[i].done = true;
        }
    }

    /* Advance completion: user looks ahead to Friday 2026-11-27 and marks CS Project done! */
    Date d_fri = date_make(2026, 11, 27);
    int fri_idx = planner_materialize_dated_rule(app, 1, d_fri);
    assert(fri_idx >= 0);
    app->dated[fri_idx].done = true;

    /* Now Tuesday 2026-11-24 arrives! */
    Date d_tue = date_make(2026, 11, 24);
    planner_sync_to_date(app, d_tue);

    /* Verify:
     * 1) Monday's unfinished "CS Project" carried over to Tuesday with carried_over=true & origin=Mon
     * 2) Tuesday got a fresh "Morning stretch" (since Monday's was done)
     */
    bool found_carried_cs = false;
    bool found_tue_stretch = false;
    for (int i = 0; i < app->dated_count; i++) {
        DatedTask *t = &app->dated[i];
        if (date_eq(t->scheduled_date, d_tue) && t->rule_id == r_mon_fri.id) {
            assert(t->carried_over == true);
            assert(date_eq(t->origin_date, d_mon));
            assert(t->done == false);
            found_carried_cs = true;
        }
        if (date_eq(t->scheduled_date, d_tue) && t->rule_id == r_daily.id) {
            assert(t->carried_over == false);
            assert(t->done == false);
            found_tue_stretch = true;
        }
    }
    assert(found_carried_cs && found_tue_stretch);

    /* Finish the carried CS Project on Tuesday, then fast-forward to Friday 2026-11-27 */
    for (int i = 0; i < app->dated_count; i++) {
        if (date_eq(app->dated[i].scheduled_date, d_tue)) {
            app->dated[i].done = true;
        }
    }
    planner_sync_to_date(app, d_fri);

    /* Verify Friday's CS Project (completed in advance!) stayed done and wasn't duplicated! */
    int fri_cs_count = 0;
    for (int i = 0; i < app->dated_count; i++) {
        DatedTask *t = &app->dated[i];
        if (date_eq(t->scheduled_date, d_fri) && t->rule_id == r_mon_fri.id) {
            fri_cs_count++;
            assert(t->done == true);
        }
    }
    assert(fri_cs_count == 1);

    /* Verify predefined repeat modes per tab */
    assert(planner_default_mode_for_view(VIEW_DAILY)   == SCHED_ONCE_DATE);
    assert(planner_default_mode_for_view(VIEW_MONTHLY) == SCHED_ONCE_MONTH);
    assert(planner_default_mode_for_view(VIEW_GENERAL) == SCHED_SIMPLE_TODO);
    assert(planner_default_mode_for_view(VIEW_RULES)   == SCHED_WEEKDAYS);
    assert(planner_default_mode_for_view(VIEW_DAYS)    == SCHED_ONCE_DATE);

    /* Verify 5:Days chronological scrollable agenda */
    app->view = VIEW_DAYS;
    planner_rebuild_vis(app);
    assert(app->vis_count > 10);
    for (int i = 1; i < app->vis_count; i++) {
        assert(date_cmp(app->vis[i - 1].date, app->vis[i].date) <= 0);
    }

    /* Verify flexible '/' date parser */
    Date flex;
    Date ref = date_make(2026, 11, 23);
    assert(date_parse_flexible("28", ref, true, &flex) && date_eq(flex, date_make(2026, 11, 28)));
    assert(date_parse_flexible("05", ref, true, &flex) && date_eq(flex, date_make(2026, 12, 5)));
    assert(date_parse_flexible("25.12", ref, true, &flex) && date_eq(flex, date_make(2026, 12, 25)));
    assert(date_parse_flexible("10.01", ref, true, &flex) && date_eq(flex, date_make(2027, 1, 10)));
    assert(date_parse_flexible("2027-03-14", ref, false, &flex) && date_eq(flex, date_make(2027, 3, 14)));
    assert(!date_parse_flexible("25 pages to read", ref, true, &flex));

    /* Verify Notes & Rule tombstone refresh */
    AppState *napp = calloc(1, sizeof(AppState));
    assert(napp != NULL);
    napp->paths = app->paths;
    storage_load_state(napp);
    /* Verify default note visibility & expand states */
    assert(napp->show_notes[VIEW_DAILY]     == true);
    assert(napp->show_notes[VIEW_DAYS]      == false);
    assert(napp->show_notes[VIEW_MONTHLY]   == false);
    assert(napp->show_notes[VIEW_GENERAL]   == true);
    assert(napp->show_notes[VIEW_RULES]     == true);
    assert(napp->expand_notes[VIEW_DAILY]   == false);
    assert(napp->expand_notes[VIEW_DAYS]    == false);
    assert(napp->expand_notes[VIEW_MONTHLY] == false);
    assert(napp->expand_notes[VIEW_GENERAL] == false);
    assert(napp->expand_notes[VIEW_RULES]   == false);

    /* Verify word-wrapping spans (both space breaks and unbroken long tokens) */
    Utf8Span spans[16];
    int nsp = utf8_wrap_spans("Hello world from meowdo", 11, spans, 16);
    assert(nsp == 2);
    assert(spans[0].start == 0 && spans[0].len == 11); /* "Hello world" */
    assert(spans[1].start == 12 && spans[1].len == 11); /* "from meowdo" */

    nsp = utf8_wrap_spans("abcdefgh", 5, spans, 16);
    assert(nsp == 2);
    assert(spans[0].start == 0 && spans[0].len == 5);
    assert(spans[1].start == 5 && spans[1].len == 3);

    /* Verify skipped tombstone recovery when re-enabling a rule */
    Date now_d = date_today();
    napp->rules[0] = (RecurrenceRule){
        .id = 1, .enabled = false, .type = RULE_DAILY, .tag = "none", .text = "Finish day"
    };
    napp->rule_count = 1;
    napp->dated[0] = (DatedTask){
        .id = 2, .rule_id = 1, .scheduled_date = now_d, .origin_date = now_d,
        .skipped = true, .tag = "none", .text = "Finish day"
    };
    napp->dated_count = 1;
    napp->rules[0].enabled = true;
    planner_refresh_rule_instances(napp, 1, now_d);
    int pend_c = 0;
    planner_date_counts(napp, now_d, now_d, &pend_c, NULL, NULL);
    assert(pend_c == 1);
    planner_date_counts(napp, date_add_days(now_d, 1), now_d, &pend_c, NULL, NULL);
    assert(pend_c == 1);

    /* Verify O(N) batch month counter matches per-date counter across entire month */
    int mp[32], md_arr[32], mov[32];
    planner_month_day_counts(napp, now_d.year, now_d.month, now_d, mp, md_arr, mov);
    int dim_now = date_days_in_month(now_d.year, now_d.month);
    for (int d = 1; d <= dim_now; d++) {
        int p1 = 0, d1 = 0, o1 = 0;
        planner_date_counts(napp, date_make(now_d.year, now_d.month, d), now_d, &p1, &d1, &o1);
        assert(mp[d] == p1 && md_arr[d] == d1 && mov[d] == o1);
    }

    /* Add a Note on Today: verify it sorts AFTER tasks and hides in 2:Days by default */
    napp->dated[napp->dated_count++] = (DatedTask){
        .id = 10, .rule_id = 0, .scheduled_date = now_d, .origin_date = now_d,
        .is_note = true, .tag = "info", .text = "Lecture in room 304"
    };
    napp->view = VIEW_DAILY;
    planner_rebuild_vis(napp);
    assert(napp->vis_count == 2);
    assert(!planner_vis_is_note(napp, &napp->vis[0]));
    assert(planner_vis_is_note(napp, &napp->vis[1]));
    assert(napp->stat_pend == 1); /* Note does not inflate pending task count */

    napp->view = VIEW_DAYS;
    planner_rebuild_vis(napp);
    assert(napp->hidden_note_count == 1); /* Hidden by default in 2:Days */
    napp->show_notes[VIEW_DAYS] = true;
    planner_rebuild_vis(napp);
    assert(napp->hidden_note_count == 0);
    int day_note_i = -1;
    for (int i = 0; i < napp->vis_count; i++) {
        if (planner_vis_is_note(napp, &napp->vis[i])) { day_note_i = i; break; }
    }
    assert(day_note_i >= 0);
    /* Notes stay inside their day group, after that day's tasks. */
    for (int i = day_note_i + 1; i < napp->vis_count; i++) {
        if (!date_eq(napp->vis[i].date, napp->vis[day_note_i].date)) continue;
        assert(planner_vis_is_note(napp, &napp->vis[i]));
    }
    free(napp);

    /* Verify storage save + reload preserves everything (including '\n' & '\\' in notes) */
    Todo ml_note = {
        .is_note = true, .tag = "notes",
        .text = "Первая строка\n\n    Отступ C:\\path\\file\nТретья строка"
    };
    app->todos[app->todo_count++] = ml_note;
    storage_save_all(app);
    AppState *reloaded = calloc(1, sizeof(AppState));
    assert(reloaded != NULL);
    reloaded->paths = app->paths;
    storage_load_all(reloaded);
    assert(reloaded->rule_count == 4);
    assert(reloaded->rules[0].week_parity == WEEK_PARITY_ANY);
    assert(reloaded->rules[1].week_parity == WEEK_PARITY_EVEN);
    planner_format_rule_sched(&reloaded->rules[1], sbuf, sizeof(sbuf));
    assert(strcmp(sbuf, "Mon,Fri (even weeks)") == 0);
    assert(reloaded->dated_count == app->dated_count);
    assert(date_eq(reloaded->last_sync_date, d_fri));
    assert(reloaded->todo_count == 1);
    assert(reloaded->todos[0].is_note == true);
    assert(strcmp(reloaded->todos[0].text, ml_note.text) == 0);

    /* Legacy 12-field rules.txt (no parity column) loads as WEEK_PARITY_ANY */
    FILE *legacy = fopen(reloaded->paths.rules_file, "w");
    assert(legacy != NULL);
    fprintf(legacy, "7|1|-|1|5|1|1|1|old|Legacy Mon-Fri|1700000000|0\n");
    fclose(legacy);
    AppState *legacy_app = calloc(1, sizeof(AppState));
    assert(legacy_app != NULL);
    legacy_app->paths = app->paths;
    storage_load_rules(legacy_app);
    assert(legacy_app->rule_count == 1);
    assert(legacy_app->rules[0].week_parity == WEEK_PARITY_ANY);
    assert(strcmp(legacy_app->rules[0].text, "Legacy Mon-Fri") == 0);
    free(legacy_app);

    free(reloaded);
    remove_test_files(&app->paths);
    free(app);
    printf("[OK] planner sync, carryover & advance completion tests passed\n");
}

static void test_skipped_catch_up_after_restart(void) {
    AppState *app = calloc(1, sizeof(*app));
    assert(app);
    init_test_paths(&app->paths);
    Date monday = date_make(2026, 11, 23);
    Date tuesday = date_add_days(monday, 1);
    app->rules[app->rule_count++] = (RecurrenceRule){
        .id = 42, .enabled = true, .type = RULE_WEEKDAYS, .weekday_mask = 1,
        .text = "Monday only"
    };
    planner_sync_to_date(app, monday);
    assert(app->dated_count == 1);
    app->dated[0].skipped = true;
    storage_save_all(app);

    storage_load_all(app);
    assert(app->dated_count == 1 && app->dated[0].skipped);
    planner_sync_to_date(app, tuesday);
    int pending = -1;
    planner_date_counts(app, tuesday, tuesday, &pending, NULL, NULL);
    assert(pending == 0 && app->dated_count == 0);
    storage_load_all(app);
    assert(app->dated_count == 0 && date_eq(app->last_sync_date, tuesday));

    Date next_monday = date_add_days(monday, 7);
    planner_sync_to_date(app, next_monday);
    assert(app->dated_count == 1 && !app->dated[0].carried_over);
    assert(date_eq(app->dated[0].origin_date, next_monday));
    remove_test_files(&app->paths);
    free(app);
    printf("[OK] skipped occurrences survive restart and catch-up\n");
}

static void test_catch_up_window(void) {
    AppState *app = calloc(1, sizeof(*app));
    assert(app);
    init_test_paths(&app->paths);
    Date today = date_make(2028, 3, 1);
    Date start = date_add_days(today, -366);
    app->last_sync_date = date_add_days(start, -10);
    app->next_id = 100;
    app->rules[app->rule_count++] = (RecurrenceRule){
        .id = 7, .enabled = true, .type = RULE_DAILY, .text = "daily"
    };
    app->rules[app->rule_count++] = (RecurrenceRule){
        .id = 3, .enabled = true, .type = RULE_DAILY, .is_note = true, .text = "note"
    };
    /* A completed origin and a skip cross the first bitmap word boundary. */
    for (int i = 0; i <= 32; i++) {
        int idx = planner_materialize_dated_rule(app, 0, date_add_days(start, i));
        assert(idx == i);
        app->dated[idx].skipped = i == 32;
        app->dated[idx].done = i != 32;
    }
    int future = planner_materialize_dated_rule(app, 0, date_add_days(today, 1));
    assert(future == 33);
    planner_sync_to_date(app, today);
    assert(app->dated_count == 35);
    assert(date_eq(app->dated[32].scheduled_date, date_add_days(today, 1)));
    assert(app->dated[33].carried_over && date_eq(app->dated[33].scheduled_date, today));
    assert(date_eq(app->dated[33].origin_date, date_add_days(start, 33)));
    assert(app->dated[34].is_note && date_eq(app->dated[34].origin_date, today));
    planner_sync_to_date(app, today);
    assert(app->dated_count == 35);
    remove_test_files(&app->paths);
    free(app);
    printf("[OK] bounded catch-up, completed origins and future pending tasks\n");
}

static void test_large_note_roundtrip(void) {
    assert(MAX_LINE >= 8192); /* 4x the original 2048-byte note limit */

    AppState *app = calloc(1, sizeof(AppState));
    assert(app != NULL);
    init_test_paths(&app->paths);

    Todo *t = &app->todos[app->todo_count++];
    memset(t, 0, sizeof(*t));
    t->is_note = true;
    snprintf(t->tag, sizeof(t->tag), "big");
    const int n = MAX_LINE - 1;
    for (int i = 0; i < n; i++) t->text[i] = (char)('a' + (i % 26));
    t->text[n] = '\0';
    Todo *escaped = &app->todos[app->todo_count++];
    escaped->is_note = true;
    memset(escaped->text, '\\', n);
    escaped->text[n] = '\0';
    strcpy(app->todos[app->todo_count++].text, "after escaped note");

    storage_save_todos(app);

    AppState *loaded = calloc(1, sizeof(AppState));
    assert(loaded != NULL);
    loaded->paths = app->paths;
    storage_load_todos(loaded);
    assert(loaded->todo_count == 3);
    assert(strlen(loaded->todos[0].text) == (size_t)n);
    assert(strcmp(loaded->todos[0].text, app->todos[0].text) == 0);
    assert(strcmp(loaded->todos[1].text, escaped->text) == 0);
    assert(strcmp(loaded->todos[2].text, "after escaped note") == 0);

    /* Reload shorter text over the same previously full slots. */
    strcpy(t->text, "short");
    t->is_note = false;
    storage_save_todos(app);
    storage_load_todos(loaded);
    assert(!loaded->todos[0].is_note && strcmp(loaded->todos[0].text, "short") == 0);

    free(loaded);
    remove_test_files(&app->paths);
    free(app);
    printf("[OK] large note storage roundtrip tests passed\n");
}

static int find_vis_text(const AppState *app, const char *text) {
    for (int i = 0; i < app->vis_count; i++) {
        if (strcmp(planner_vis_text(app, &app->vis[i]), text) == 0) return i;
    }
    return -1;
}

static int find_vis_date(const AppState *app, Date d) {
    for (int i = 0; i < app->vis_count; i++) {
        if (date_eq(app->vis[i].date, d)) return i;
    }
    return -1;
}

static int count_vis_date(const AppState *app, Date d) {
    int count = 0;
    for (int i = 0; i < app->vis_count; i++) {
        if (date_eq(app->vis[i].date, d)) count++;
    }
    return count;
}

static void test_days_rule_preview_horizon(void) {
    AppState *app = calloc(1, sizeof(AppState));
    assert(app != NULL);

    Date today = date_today();
    Date horizon = date_add_days(today, 90);

    app->rules[app->rule_count++] = (RecurrenceRule){
        .id = 1, .enabled = true, .type = RULE_DAILY,
        .tag = "none", .text = "Daily preview"
    };
    app->rules[app->rule_count++] = (RecurrenceRule){
        .id = 2, .enabled = true, .type = RULE_WEEKDAYS,
        .weekday_mask = 0x7FU, .tag = "none", .text = "Weekday preview"
    };
    app->rules[app->rule_count++] = (RecurrenceRule){
        .id = 3, .enabled = true, .type = RULE_MONTH_DAY,
        .day = horizon.day, .tag = "none", .text = "Month-day preview"
    };
    app->rules[app->rule_count++] = (RecurrenceRule){
        .id = 4, .enabled = true, .type = RULE_YEAR_DAY,
        .month = horizon.month, .day = horizon.day,
        .tag = "none", .text = "Year-day preview"
    };
    app->view = VIEW_DAYS;
    planner_rebuild_vis(app);

    assert(count_vis_date(app, horizon) == 4);
    assert(find_vis_date(app, date_add_days(today, 91)) < 0);

    int saved = planner_materialize_dated_rule(app, 0, date_add_days(today, 32));
    int skipped = planner_materialize_dated_rule(app, 0, horizon);
    assert(saved >= 0 && skipped >= 0);
    strcpy(app->dated[saved].text, "Stored text");
    app->dated[skipped].skipped = true;
    strcpy(app->search, "DAILY");
    planner_rebuild_vis(app);
    assert(app->vis_count == 88);
    assert(find_vis_date(app, date_add_days(today, 32)) < 0);
    assert(find_vis_date(app, horizon) < 0);
    int total = app->stat_total;
    strcpy(app->search, "stored");
    planner_rebuild_vis(app);
    assert(app->vis_count == 1 && app->vis[0].kind == VIS_DATED);
    assert(app->stat_total == total);

    app->rules[app->rule_count++] = (RecurrenceRule){
        .id = 5, .enabled = true, .type = RULE_MONTHLY, .is_note = true,
        .text = "Monthly note", .tag = "work"
    };
    app->view = VIEW_MONTHLY;
    strcpy(app->search, "NOTE");
    planner_rebuild_vis(app);
    assert(app->vis_count == 0 && app->hidden_note_count == 12);
    app->show_notes[VIEW_MONTHLY] = true;
    planner_rebuild_vis(app);
    assert(app->vis_count == 12 && app->stat_total == 0);
    strcpy(app->filter_tag, "home");
    planner_rebuild_vis(app);
    assert(app->vis_count == 0 && app->utag_counts[0] == 12);

    free(app);
    printf("[OK] days rule preview horizon tests passed\n");
}

static void test_note_grouping(void) {
    AppState *app = calloc(1, sizeof(AppState));
    assert(app != NULL);
    app->next_id = 1;
    for (int v = 0; v < VIEW_COUNT; v++) app->show_notes[v] = true;

    Date today = date_today();
    Date tomorrow = date_add_days(today, 1);
    Date next_month = date_add_months(date_make(today.year, today.month, 1), 1);

    app->dated[app->dated_count++] = (DatedTask){
        .id = planner_next_id(app), .scheduled_date = today, .origin_date = today,
        .tag = "none", .text = "today task"
    };
    app->dated[app->dated_count++] = (DatedTask){
        .id = planner_next_id(app), .scheduled_date = today, .origin_date = today,
        .is_note = true, .tag = "none", .text = "today note"
    };
    app->dated[app->dated_count++] = (DatedTask){
        .id = planner_next_id(app), .scheduled_date = tomorrow, .origin_date = tomorrow,
        .tag = "none", .text = "tomorrow task"
    };
    app->dated[app->dated_count++] = (DatedTask){
        .id = planner_next_id(app), .scheduled_date = tomorrow, .origin_date = tomorrow,
        .is_note = true, .tag = "none", .text = "tomorrow note"
    };

    app->monthly[app->monthly_count++] = (MonthlyTask){
        .id = planner_next_id(app), .year = today.year, .month = today.month,
        .origin_year = today.year, .origin_month = today.month,
        .tag = "none", .text = "month task"
    };
    app->monthly[app->monthly_count++] = (MonthlyTask){
        .id = planner_next_id(app), .year = today.year, .month = today.month,
        .origin_year = today.year, .origin_month = today.month,
        .is_note = true, .tag = "none", .text = "month note"
    };
    app->monthly[app->monthly_count++] = (MonthlyTask){
        .id = planner_next_id(app), .year = next_month.year, .month = next_month.month,
        .origin_year = next_month.year, .origin_month = next_month.month,
        .tag = "none", .text = "next month task"
    };
    app->monthly[app->monthly_count++] = (MonthlyTask){
        .id = planner_next_id(app), .year = next_month.year, .month = next_month.month,
        .origin_year = next_month.year, .origin_month = next_month.month,
        .is_note = true, .tag = "none", .text = "next month note"
    };

    app->view = VIEW_DAYS;
    planner_rebuild_vis(app);
    int tt = find_vis_text(app, "today task");
    int tn = find_vis_text(app, "today note");
    int mt = find_vis_text(app, "tomorrow task");
    int mn = find_vis_text(app, "tomorrow note");
    assert(tt >= 0 && tn >= 0 && mt >= 0 && mn >= 0);
    assert(tt < tn && tn < mt && mt < mn);

    app->view = VIEW_MONTHLY;
    planner_rebuild_vis(app);
    int cur_t = find_vis_text(app, "month task");
    int cur_n = find_vis_text(app, "month note");
    int next_t = find_vis_text(app, "next month task");
    int next_n = find_vis_text(app, "next month note");
    assert(cur_t >= 0 && cur_n >= 0 && next_t >= 0 && next_n >= 0);
    assert(cur_t < cur_n && cur_n < next_t && next_t < next_n);

    app->view = VIEW_DAILY;
    planner_rebuild_vis(app);
    int d_t = find_vis_text(app, "today task");
    int d_n = find_vis_text(app, "today note");
    int m_t = find_vis_text(app, "month task");
    int m_n = find_vis_text(app, "month note");
    assert(d_t >= 0 && d_n >= 0 && m_t >= 0 && m_n >= 0);
    assert(d_t < m_t && d_n > m_t && m_n > m_t);

    free(app);
    printf("[OK] note grouping tests passed\n");
}


static void test_rule_end_dates_and_badges(void) {
    RecurrenceRule r = {
        .id = 1, .enabled = true, .type = RULE_DAILY, .tag = "work",
        .text = "Daily task", .end_date = { 2026, 11, 24 }
    };
    assert(planner_rule_matches_date(&r, date_make(2026, 11, 24)) == true);
    assert(planner_rule_matches_date(&r, date_make(2026, 11, 25)) == false);

    char buf[64];
    planner_format_rule_badges(&r, buf, sizeof(buf));
    assert(strcmp(buf, "[D]") == 0);
    planner_format_rule_end(&r, buf, sizeof(buf));
    assert(strcmp(buf, "until 2026-11-24") == 0);

    r.type = RULE_WEEKDAYS;
    r.weekday_mask = (1U << 0);
    r.week_parity = WEEK_PARITY_EVEN;
    r.end_date = date_make(2026, 11, 24);
    assert(planner_rule_matches_date(&r, date_make(2026, 11, 23)) == true);
    assert(planner_rule_matches_date(&r, date_make(2026, 11, 30)) == false);
    planner_format_rule_badges(&r, buf, sizeof(buf));
    assert(strcmp(buf, "[W][E]") == 0);
    r.week_parity = WEEK_PARITY_ODD;
    planner_format_rule_badges(&r, buf, sizeof(buf));
    assert(strcmp(buf, "[W][O]") == 0);

    r.type = RULE_MONTH_DAY;
    r.day = 15;
    r.clamp_short_month = true;
    r.end_date = date_make(2026, 11, 15);
    assert(planner_rule_matches_date(&r, date_make(2026, 11, 15)) == true);
    assert(planner_rule_matches_date(&r, date_make(2026, 12, 15)) == false);
    planner_format_rule_badges(&r, buf, sizeof(buf));
    assert(strcmp(buf, "[MD]") == 0);

    r.type = RULE_YEAR_DAY;
    r.month = 12;
    r.day = 31;
    r.end_date = date_make(2026, 12, 31);
    assert(planner_rule_matches_date(&r, date_make(2026, 12, 31)) == true);
    assert(planner_rule_matches_date(&r, date_make(2027, 12, 31)) == false);
    planner_format_rule_badges(&r, buf, sizeof(buf));
    assert(strcmp(buf, "[Y]") == 0);

    r.type = RULE_MONTHLY;
    r.end_date = date_make(2026, 11, 15);
    assert(planner_rule_matches_month(&r, 2026, 11) == true);
    assert(planner_rule_matches_month(&r, 2026, 12) == false);
    planner_format_rule_badges(&r, buf, sizeof(buf));
    assert(strcmp(buf, "[M]") == 0);

    r.end_date = date_make(0, 0, 0);
    planner_format_rule_end(&r, buf, sizeof(buf));
    assert(buf[0] == '\0');
    assert(planner_rule_matches_month(&r, 2099, 1) == true);
    printf("[OK] rule end-date & badge tests passed\n");
}

static void test_tag_colors_and_storage(void) {
    AppState *app = calloc(1, sizeof(AppState));
    assert(app != NULL);
    init_test_paths(&app->paths);

    assert(planner_tag_color_get(app, "work") == 0);
    assert(planner_tag_color_set(app, "work", 5) == true);
    assert(planner_tag_color_get(app, "work") == 5);
    assert(planner_tag_color_set(app, "work", 5) == false);
    assert(planner_tag_color_set(app, "work", 0) == true);
    assert(planner_tag_color_get(app, "work") == 0);
    assert(planner_tag_color_set(app, "work", 4) == true);
    assert(planner_tag_color_set(app, "home", 1) == true);

    app->rules[0] = (RecurrenceRule){
        .id = 7, .enabled = true, .type = RULE_MONTHLY,
        .tag = "work", .text = "Monthly goal",
        .end_date = { 2026, 12, 31 }
    };
    app->rule_count = 1;
    storage_save_all(app);

    AppState *loaded = calloc(1, sizeof(AppState));
    assert(loaded != NULL);
    loaded->paths = app->paths;
    storage_load_all(loaded);
    assert(loaded->rule_count == 1);
    assert(date_eq(loaded->rules[0].end_date, date_make(2026, 12, 31)));
    assert(planner_tag_color_get(loaded, "work") == 4);
    assert(planner_tag_color_get(loaded, "home") == 1);

    /* Legacy rule rows without end-date column still load, with no end date. */
    FILE *legacy = fopen(loaded->paths.rules_file, "w");
    assert(legacy != NULL);
    fprintf(legacy, "8|1|-|0|0|1|1|1|none|Legacy|1700000000|0|0\n");
    fclose(legacy);
    AppState *legacy_app = calloc(1, sizeof(AppState));
    assert(legacy_app != NULL);
    legacy_app->paths = app->paths;
    storage_load_rules(legacy_app);
    assert(legacy_app->rule_count == 1);
    assert(!date_is_valid(legacy_app->rules[0].end_date));

    free(legacy_app);
    free(loaded);
    remove_test_files(&app->paths);
    free(app);
    printf("[OK] tag color & end-date storage tests passed\n");
}


static void test_rule_end_refresh(void) {
    AppState *app = calloc(1, sizeof(AppState));
    assert(app != NULL);
    init_test_paths(&app->paths);
    app->next_id = 100;
    app->last_sync_date = date_make(2026, 11, 24);

    app->rules[0] = (RecurrenceRule){
        .id = 42, .enabled = true, .type = RULE_DAILY,
        .tag = "work", .text = "Ongoing", .end_date = { 2026, 11, 24 }
    };
    app->rule_count = 1;

    app->dated[0] = (DatedTask){
        .id = 90, .rule_id = 42, .scheduled_date = { 2026, 11, 24 },
        .origin_date = { 2026, 11, 24 }, .tag = "work", .text = "Old text"
    };
    app->dated[1] = (DatedTask){
        .id = 91, .rule_id = 42, .scheduled_date = { 2026, 11, 25 },
        .origin_date = { 2026, 11, 25 }, .tag = "work", .text = "Past end"
    };
    app->dated[2] = (DatedTask){
        .id = 92, .rule_id = 42, .scheduled_date = { 2026, 11, 25 },
        .origin_date = { 2026, 11, 25 }, .done = true,
        .tag = "work", .text = "Done past end"
    };
    app->dated_count = 3;

    planner_refresh_rule_instances(app, 42, date_make(2026, 11, 24));
    assert(app->dated_count == 2);
    assert(app->dated[0].id == 90);
    assert(strcmp(app->dated[0].text, "Ongoing") == 0);
    assert(app->dated[1].id == 92);

    app->rules[0] = (RecurrenceRule){
        .id = 43, .enabled = true, .type = RULE_MONTHLY,
        .tag = "home", .text = "Monthly", .end_date = { 2026, 11, 30 }
    };
    app->rule_count = 1;
    app->monthly[0] = (MonthlyTask){
        .id = 93, .rule_id = 43, .year = 2026, .month = 11,
        .origin_year = 2026, .origin_month = 11, .tag = "home"
    };
    app->monthly[1] = (MonthlyTask){
        .id = 94, .rule_id = 43, .year = 2026, .month = 12,
        .origin_year = 2026, .origin_month = 12, .tag = "home"
    };
    app->monthly[2] = (MonthlyTask){
        .id = 95, .rule_id = 43, .year = 2026, .month = 12,
        .origin_year = 2026, .origin_month = 12, .done = true, .tag = "home"
    };
    app->monthly_count = 3;

    planner_refresh_rule_instances(app, 43, date_make(2026, 11, 24));
    assert(app->monthly_count == 2);
    assert(app->monthly[0].id == 93);
    assert(app->monthly[1].id == 95);

    remove_test_files(&app->paths);
    free(app);
    printf("[OK] rule end-date refresh tests passed\n");
}

int main(void) {
    setlocale(LC_ALL, "C.UTF-8");
    test_dates();
    test_textbuf_utf8_and_arrows();
    test_planner_carryover_and_advance_done();
    test_skipped_catch_up_after_restart();
    test_catch_up_window();
    test_large_note_roundtrip();
    test_note_grouping();
    test_days_rule_preview_horizon();
    test_rule_end_dates_and_badges();
    test_tag_colors_and_storage();
    test_rule_end_refresh();
    printf("ALL CORE TESTS PASSED!\n");
    return 0;
}
