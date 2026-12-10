#include "calendar.h"
#include "actions.h"
#include "date_utils.h"
#include "editor.h"
#include "planner.h"
#include "ui.h"
#include "utf8.h"
#include <stdio.h>
#include <string.h>

static void draw_calendar_cell_wide(WINDOW *win, int y, int x, int day,
                                    int pend, int done, int ov,
                                    bool is_sel, bool is_today, bool dim_sel) {
    int day_attr = A_DIM;
    if (is_sel && !dim_sel) day_attr = COLOR_PAIR(C_SEL) | A_BOLD;
    else if (is_sel)        day_attr = COLOR_PAIR(C_HDR) | A_BOLD | A_UNDERLINE;
    else if (is_today)      day_attr = COLOR_PAIR(C_GREEN) | A_BOLD | A_UNDERLINE;
    else if (ov > 0)        day_attr = COLOR_PAIR(C_PIN) | A_BOLD;
    else if (pend > 0)      day_attr = COLOR_PAIR(C_PEND) | A_BOLD;
    else if (done > 0)      day_attr = COLOR_PAIR(C_GREEN) | A_BOLD;

    wattron(win, day_attr);
    mvwprintw(win, y, x, "%2d", day);
    wattroff(win, day_attr);

    char cnt_str[8] = "   ";
    if (pend > 0 && pend <= 9) {
        snprintf(cnt_str, sizeof(cnt_str), "(%d)", pend);
    } else if (pend > 9) {
        snprintf(cnt_str, sizeof(cnt_str), "+%2d", pend > 99 ? 99 : pend);
    }

    int cnt_attr = A_DIM;
    if (is_sel && !dim_sel) cnt_attr = COLOR_PAIR(C_SEL) | A_BOLD;
    else if (ov > 0)        cnt_attr = COLOR_PAIR(C_PIN) | A_BOLD;
    else if (pend > 0)      cnt_attr = COLOR_PAIR(C_HDR) | A_BOLD;

    wattron(win, cnt_attr);
    mvwprintw(win, y, x + 2, "%s", cnt_str);
    wattroff(win, cnt_attr);
}

static void draw_calendar_cell_compact(WINDOW *win, int y, int x, int stride,
                                       int day, int pend, int done, int ov,
                                       bool is_sel, bool is_today) {
    int attr = A_DIM;
    if (is_sel)        attr = COLOR_PAIR(C_SEL) | A_BOLD;
    else if (is_today) attr = COLOR_PAIR(C_GREEN) | A_BOLD | A_UNDERLINE;
    else if (ov > 0)   attr = COLOR_PAIR(C_PIN) | A_BOLD;
    else if (pend > 0) attr = COLOR_PAIR(C_PEND) | A_BOLD;
    else if (done > 0) attr = COLOR_PAIR(C_GREEN) | A_BOLD;

    wattron(win, attr);
    if (stride >= 5) {
        if (pend > 0 && pend <= 9) mvwprintw(win, y, x, "%2d:%d", day, pend);
        else if (pend > 9)         mvwprintw(win, y, x, "%2d:+", day);
        else                       mvwprintw(win, y, x, "%2d  ", day);
    } else {
        char c = ' ';
        if (pend > 0 && pend <= 9) c = (char)('0' + pend);
        else if (pend > 9)         c = '+';
        mvwprintw(win, y, x, "%2d%c", day, c);
    }
    wattroff(win, attr);
}

int calendar_draw_display(WINDOW *win, int start_y, int start_x, int max_w,
                          const AppState *app) {
    if (!win || max_w < 27) return 0;

    Date today = date_today();
    Date focus = date_is_valid(app->active_date) ? app->active_date : today;
    int y = start_y;

    wattron(win, COLOR_PAIR(C_HDR) | A_BOLD);
    mvwprintw(win, y++, start_x, "[ %s %04d ]",
              date_month_name(focus.month), focus.year);
    wattroff(win, COLOR_PAIR(C_HDR) | A_BOLD);

    int stride = 4;
    if (max_w >= 41)      stride = 6;
    else if (max_w >= 34) stride = 5;

    wattron(win, A_DIM | A_BOLD);
    if (stride == 6) {
        mvwprintw(win, y++, start_x, "Mo    Tu    We    Th    Fr    Sa    Su");
    } else if (stride == 5) {
        mvwprintw(win, y++, start_x, "Mo   Tu   We   Th   Fr   Sa   Su");
    } else {
        mvwprintw(win, y++, start_x, "Mo  Tu  We  Th  Fr  Sa  Su");
    }
    wattroff(win, A_DIM | A_BOLD);

    int first_wd = date_weekday(date_make(focus.year, focus.month, 1));
    int dim = date_days_in_month(focus.year, focus.month);
    int col = first_wd;

    int pend_arr[32], done_arr[32], ov_arr[32];
    planner_month_day_counts(app, focus.year, focus.month, today,
                             pend_arr, done_arr, ov_arr);

    for (int d = 1; d <= dim; d++) {
        Date cell = date_make(focus.year, focus.month, d);
        int pend = pend_arr[d], done = done_arr[d], ov = ov_arr[d];

        bool is_today = date_eq(cell, today);
        bool is_sel   = (app->view == VIEW_DAYS) ? date_eq(cell, focus) : is_today;

        int cx = start_x + col * stride;
        if (stride == 6) {
            draw_calendar_cell_wide(win, y, cx, d, pend, done, ov, is_sel, is_today, false);
        } else {
            draw_calendar_cell_compact(win, y, cx, stride, d, pend, done, ov, is_sel, is_today);
        }

        col++;
        if (col == 7 && d < dim) {
            col = 0;
            y++;
        }
    }

    return (y - start_y) + 1;
}

static void calendar_draw_day_preview(WINDOW *win, int start_y, int max_y, int pw,
                                      const AppState *app, Date cursor, Date today) {
    char pretty[48];
    date_format_pretty(cursor, pretty, sizeof(pretty));

    int pend = 0, done = 0, ov = 0;
    planner_date_counts(app, cursor, today, &pend, &done, &ov);

    wattron(win, COLOR_PAIR(C_BORDER) | A_DIM);
    mvwhline(win, start_y, 2, ACS_HLINE, pw - 4);
    wattroff(win, COLOR_PAIR(C_BORDER) | A_DIM);

    wattron(win, COLOR_PAIR(C_HDR) | A_BOLD);
    mvwprintw(win, start_y + 1, 3, "%s", pretty);
    wattroff(win, COLOR_PAIR(C_HDR) | A_BOLD);

    wattron(win, A_DIM);
    mvwprintw(win, start_y + 1, pw - 23, "(%d left, %d done)", pend, done);
    wattroff(win, A_DIM);

    int row = start_y + 2;
    int shown = 0;

    for (int i = 0; i < app->dated_count && row <= max_y; i++) {
        const DatedTask *t = &app->dated[i];
        if (t->skipped || !date_eq(t->scheduled_date, cursor)) continue;

        char clipped[MAX_LINE];
        utf8_trunc_to_width(t->text, clipped, sizeof(clipped), pw - 12);
        int attr = t->is_note ? COLOR_PAIR(C_BONGO)
                              : (t->done ? (COLOR_PAIR(C_DONE) | A_DIM)
                                         : (t->carried_over ? (COLOR_PAIR(C_PIN) | A_BOLD)
                                                            : COLOR_PAIR(C_PEND)));
        char badge = t->is_note ? '-' : (t->done ? 'x' : (t->carried_over ? '!' : ' '));
        wattron(win, attr);
        mvwprintw(win, row++, 4, "[%c] %s", badge, clipped);
        wattroff(win, attr);
        shown++;
    }

    if (date_cmp(cursor, today) > 0) {
        for (int ri = 0; ri < app->rule_count && row <= max_y; ri++) {
            const RecurrenceRule *r = &app->rules[ri];
            if (!planner_rule_matches_date(r, cursor)) continue;
            bool exists = false;
            for (int i = 0; i < app->dated_count; i++) {
                if (app->dated[i].rule_id == r->id &&
                    date_eq(app->dated[i].origin_date, cursor)) {
                    exists = true;
                    break;
                }
            }
            if (exists) continue;

            char clipped[MAX_LINE];
            utf8_trunc_to_width(r->text, clipped, sizeof(clipped), pw - 14);
            wattron(win, r->is_note ? COLOR_PAIR(C_BONGO) : COLOR_PAIR(C_PEND));
            mvwprintw(win, row++, 4, "[%c] %s", r->is_note ? '-' : '~', clipped);
            wattroff(win, r->is_note ? COLOR_PAIR(C_BONGO) : COLOR_PAIR(C_PEND));
            shown++;
        }
    }

    if (shown == 0 && row <= max_y) {
        wattron(win, A_DIM);
        mvwprintw(win, row, 4, "No tasks on this date. Press [n] or [Enter] to add one.");
        wattroff(win, A_DIM);
    }
}

static void calendar_draw_modal(WINDOW *win, int ph, int pw,
                                const AppState *app, Date cursor, Date today,
                                bool nav_header) {
    werase(win);
    wattron(win, COLOR_PAIR(C_BORDER) | A_BOLD);
    box(win, 0, 0);
    wattroff(win, COLOR_PAIR(C_BORDER) | A_BOLD);

    wattron(win, COLOR_PAIR(C_TOPBAR) | A_BOLD);
    mvwprintw(win, 0, 2, " =^..^=  Calendar ");
    wattroff(win, COLOR_PAIR(C_TOPBAR) | A_BOLD);

    if (nav_header) {
        char hdr[64];
        snprintf(hdr, sizeof(hdr), " < %s >   ^ %04d v ",
                 date_month_name(cursor.month), cursor.year);
        int hx = (pw - (int)strlen(hdr)) / 2;
        if (hx < 3) hx = 3;
        wattron(win, COLOR_PAIR(C_SEL) | A_BOLD);
        mvwprintw(win, 2, hx, "%s", hdr);
        wattroff(win, COLOR_PAIR(C_SEL) | A_BOLD);
    } else {
        char hdr[64];
        snprintf(hdr, sizeof(hdr), "%s %04d", date_month_name(cursor.month), cursor.year);
        int total_w = (int)strlen(hdr) + 6;
        int hx = (pw - total_w) / 2;
        if (hx < 3) hx = 3;
        wattron(win, COLOR_PAIR(C_HDR) | A_BOLD);
        mvwprintw(win, 2, hx, "%s", hdr);
        wattroff(win, COLOR_PAIR(C_HDR) | A_BOLD);
        wattron(win, A_DIM);
        wprintw(win, " [Tab]");
        wattroff(win, A_DIM);
    }

    int gx = (pw - 41) / 2;
    if (gx < 3) gx = 3;

    wattron(win, A_BOLD);
    mvwprintw(win, 4, gx, "Mo    Tu    We    Th    Fr    Sa    Su");
    wattroff(win, A_BOLD);

    int first_wd = date_weekday(date_make(cursor.year, cursor.month, 1));
    int dim = date_days_in_month(cursor.year, cursor.month);
    int gy = 5;
    int col = first_wd;

    int pend_arr[32], done_arr[32], ov_arr[32];
    planner_month_day_counts(app, cursor.year, cursor.month, today,
                             pend_arr, done_arr, ov_arr);

    for (int d = 1; d <= dim; d++) {
        Date cell = date_make(cursor.year, cursor.month, d);
        int pend = pend_arr[d], done = done_arr[d], ov = ov_arr[d];

        bool is_sel   = date_eq(cell, cursor);
        bool is_today = date_eq(cell, today);
        draw_calendar_cell_wide(win, gy, gx + col * 6, d, pend, done, ov,
                                is_sel, is_today, nav_header);

        col++;
        if (col == 7 && d < dim) {
            col = 0;
            gy++;
        }
    }

    calendar_draw_day_preview(win, 12, ph - 4, pw, app, cursor, today);

    wattron(win, A_DIM);
    if (nav_header) {
        mvwprintw(win, ph - 2, 3, "%.*s", pw - 6,
                  "Left/Right(h/l):month  Up/Down(k/j):year  Tab:days  Enter:open  Esc:close");
    } else {
        mvwprintw(win, ph - 2, 3, "%.*s", pw - 6,
                  "Arrows/hjkl:day  Tab:month/year  /:date  t:today  n:add  Enter:open  Esc:close");
    }
    wattroff(win, A_DIM);
    wrefresh(win);
}

static bool calendar_add_on_date(AppState *app, Date target) {
    TaskForm form;
    memset(&form, 0, sizeof(form));
    form.is_note           = false;
    form.mode              = SCHED_ONCE_DATE;
    form.target_date       = target;
    form.weekday_mask      = (1U << date_weekday(target));
    form.month             = target.month;
    form.day               = target.day;
    form.clamp_short_month = true;
    snprintf(form.tag, sizeof(form.tag), "%s",
             app->filter_tag[0] ? app->filter_tag : "none");
    form.tag_color = planner_tag_color_get(app, form.tag);

    if (!popup_edit_task_form("New Task on Date", &form, app)) {
        return false;
    }

    if (actions_insert_form(app, &form, NULL, false)) {
        planner_set_msg(app, "added! nya~");
        return true;
    }
    return false;
}

bool calendar_open_popup(AppState *app) {
    int rows = 0, cols = 0;
    getmaxyx(stdscr, rows, cols);
    int pw = (cols < 84) ? cols - 2 : 84;
    int ph = (rows < 22) ? rows - 2 : 21;
    if (pw < 48 || ph < 16) {
        planner_set_msg(app, "enlarge terminal for calendar~");
        return false;
    }

    int px = (cols - pw) / 2;
    int py = (rows - ph) / 2;
    WINDOW *win = newwin(ph, pw, py, px);
    if (!win) return false;
    keypad(win, TRUE);

    Date cursor = date_is_valid(app->active_date) ? app->active_date : date_today();
    bool nav_header = false;
    bool changed = false;

    while (1) {
        Date today = date_today();
        calendar_draw_modal(win, ph, pw, app, cursor, today, nav_header);

        int ch = wgetch(win);
        if (ch == KEY_RESIZE) {
            getmaxyx(stdscr, rows, cols);
            pw = (cols < 84) ? cols - 2 : 84;
            ph = (rows < 22) ? rows - 2 : 21;
            if (pw < 48 || ph < 16) break;
            px = (cols - pw) / 2;
            py = (rows - ph) / 2;
            delwin(win);
            ui_repaint_background();
            win = newwin(ph, pw, py, px);
            if (!win) break;
            keypad(win, TRUE);
            continue;
        }
        if (ch == 27 || ch == 'c' || ch == 'q' || ch == 3) {
            break;
        } else if (ch == KEY_BRACKET_PASTE_START) {
            char sink[256];
            ui_read_bracketed_paste(win, sink, sizeof(sink));
        } else if (ch == '\t' || ch == KEY_BTAB) {
            nav_header = !nav_header;
        } else if (ch == KEY_LEFT || ch == 'h') {
            cursor = nav_header ? date_add_months(cursor, -1) : date_add_days(cursor, -1);
        } else if (ch == KEY_RIGHT || ch == 'l') {
            cursor = nav_header ? date_add_months(cursor, 1)  : date_add_days(cursor, 1);
        } else if (ch == KEY_UP || ch == 'k') {
            cursor = nav_header ? date_add_months(cursor, 12) : date_add_days(cursor, -7);
        } else if (ch == KEY_DOWN || ch == 'j') {
            cursor = nav_header ? date_add_months(cursor, -12) : date_add_days(cursor, 7);
        } else if (ch == KEY_PPAGE) {
            cursor = date_add_months(cursor, -1);
        } else if (ch == KEY_NPAGE) {
            cursor = date_add_months(cursor, 1);
        } else if (ch == 't' || ch == 'T') {
            cursor = today;
        } else if (ch == '/') {
            delwin(win);
            ui_repaint_background();
            char dbuf[64] = "";
            if (popup_edit_text("Go to Date",
                                "enter DD, DD.MM, DD.MM.YYYY, YYYY-MM-DD, or today",
                                dbuf, sizeof(dbuf), false)) {
                Date parsed;
                if (date_parse_flexible(dbuf, cursor, false, &parsed)) {
                    cursor = parsed;
                } else {
                    planner_set_msg(app, "invalid date~");
                }
            }
            win = newwin(ph, pw, py, px);
            if (!win) break;
            keypad(win, TRUE);
        } else if (ch == 'n') {
            delwin(win);
            ui_repaint_background();
            if (calendar_add_on_date(app, cursor)) {
                changed = true;
            }
            win = newwin(ph, pw, py, px);
            if (!win) break;
            keypad(win, TRUE);
        } else if (ch == '\n' || ch == '\r' || ch == KEY_ENTER) {
            int pend = 0, done = 0, ov = 0;
            planner_date_counts(app, cursor, today, &pend, &done, &ov);

            if (date_eq(cursor, today)) {
                if (app->view != VIEW_DAILY) app->filter_tag[0] = '\0';
                app->view     = VIEW_DAILY;
                app->sel      = 0;
                app->list_top = 0;
                changed       = true;
                break;
            }

            if (date_cmp(cursor, today) > 0 && (pend + done) > 0) {
                if (app->view != VIEW_DAYS) app->filter_tag[0] = '\0';
                app->view = VIEW_DAYS;
                planner_rebuild_vis(app);
                app->sel = 0;
                for (int i = 0; i < app->vis_count; i++) {
                    if (!planner_vis_is_note(app, &app->vis[i]) &&
                        date_cmp(app->vis[i].date, cursor) >= 0) {
                        app->sel = i;
                        break;
                    }
                }
                app->active_date = cursor;
                app->list_top    = 0;
                delwin(win);
                ui_repaint_background();
                return true;
            }

            delwin(win);
            ui_repaint_background();
            if (calendar_add_on_date(app, cursor)) {
                if (date_cmp(cursor, today) > 0) {
                    if (app->view != VIEW_DAYS) app->filter_tag[0] = '\0';
                    app->view = VIEW_DAYS;
                    planner_rebuild_vis(app);
                    for (int i = 0; i < app->vis_count; i++) {
                        if (date_eq(app->vis[i].date, cursor)) {
                            app->sel = i;
                            break;
                        }
                    }
                    app->active_date = cursor;
                    return true;
                }
                changed = true;
            }
            return changed;
        }
    }

    if (win) delwin(win);
    ui_repaint_background();
    if (changed) {
        planner_rebuild_vis(app);
    }
    return changed;
}
