#include "editor.h"
#include "date_utils.h"
#include "planner.h"
#include "textbuf.h"
#include "ui.h"
#include "utf8.h"
#include <limits.h>
#include <ncurses.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wctype.h>

_Static_assert(MAX_LINE <= 65535, "Utf8Span stores 16-bit byte offsets");

static void flush_pending_input(void) {
    timeout(0);
    while (getch() != ERR) {
        /* drain stray sequence */
    }
    timeout(-1);
}

static void enable_popup_keys(WINDOW *win) {
    keypad(win, TRUE);
}

static void popup_draw_line_slice(WINDOW *win, int y, int x, int field_w,
                                  const char *buf, int total_len,
                                  const TextLine *ln) {
    wattron(win, COLOR_PAIR(C_PEND) | A_BOLD);
    int pos = ln->start_byte;
    int col = 0;
    while (pos < ln->end_byte) {
        int blen = 1;
        int wcw = utf8_decode_at(buf, pos, total_len, NULL, &blen);
        char mb[MB_LEN_MAX + 1];
        if (blen > MB_LEN_MAX) blen = MB_LEN_MAX;
        memcpy(mb, buf + pos, (size_t)blen);
        mb[blen] = '\0';
        mvwaddstr(win, y, x + col, mb);
        col += wcw;
        pos += blen;
    }
    wattroff(win, COLOR_PAIR(C_PEND) | A_BOLD);

    wattrset(win, A_NORMAL);
    for (int pad = col; pad <= field_w; pad++) {
        mvwaddch(win, y, x + pad, ' ');
    }
}

static void popup_draw_textbuf(WINDOW *win, int start_row, int max_row, int field_w,
                               const TextBuf *tb, bool focused, int *scroll_top,
                               int *cur_y_out, int *cur_x_out) {
    TextLine lines[MAX_WRAP_LINES];
    int nlines = textbuf_layout_lines(tb->buf, tb->len, field_w, lines, MAX_WRAP_LINES);

    int cur_line = 0, cur_col = 0;
    textbuf_pos_to_rc(tb, field_w, &cur_line, &cur_col);

    int vis_rows = max_row - start_row + 1;
    if (vis_rows < 1) vis_rows = 1;

    if (cur_line < *scroll_top) {
        *scroll_top = cur_line;
    } else if (cur_line >= *scroll_top + vis_rows) {
        *scroll_top = cur_line - vis_rows + 1;
    }
    if (*scroll_top < 0) *scroll_top = 0;

    for (int r = 0; r < vis_rows; r++) {
        int y = start_row + r;
        int li = *scroll_top + r;
        wattrset(win, A_NORMAL);
        mvwprintw(win, y, 2, "%*s", field_w + 4, "");
        if (li >= nlines) continue;

        if (li == 0) {
            int pattr = focused ? (COLOR_PAIR(C_HDR) | A_BOLD)
                                : (COLOR_PAIR(C_HDR) | A_DIM);
            wattron(win, pattr);
            mvwaddch(win, y, 3, '>');
            wattroff(win, pattr);
            mvwaddch(win, y, 4, ' ');
        } else {
            mvwaddstr(win, y, 3, "  ");
        }

        popup_draw_line_slice(win, y, 5, field_w, tb->buf, tb->len, &lines[li]);
    }

    int cy = start_row + (cur_line - *scroll_top);
    int cx = 5 + cur_col;
    if (cy < start_row) cy = start_row;
    if (cy > max_row)   cy = max_row;
    if (cx > 5 + field_w) cx = 5 + field_w;

    *cur_y_out = cy;
    *cur_x_out = cx;
}

static const char *sched_mode_label(TaskSchedMode mode, bool is_note) {
    switch (mode) {
    case SCHED_SIMPLE_TODO: return is_note ? "Simple (Todos)" : "Simple Task (Todos)";
    case SCHED_ONCE_DATE:   return "Once on Date";
    case SCHED_ONCE_MONTH:  return is_note ? "Month Note" : "Month Goal";
    case SCHED_DAILY:       return "Every Day";
    case SCHED_WEEKDAYS:    return "Days of Week";
    case SCHED_MONTH_DAY:   return "Day of Month";
    case SCHED_YEAR_DAY:    return "Day of Year";
    case SCHED_MONTHLY_REC: return "Every Month";
    default:                return "Simple";
    }
}

#define TAG_FIELD_W 18
#define FORM_LABEL_X 3
#define MAX_TAG_CHOICES (MAX_UTAGS + 1)

typedef struct {
    char tags[MAX_TAG_CHOICES][MAX_TAG];
    int count;
    int idx;
} TagChoices;

static const char *tag_field_label(bool focused, bool insert_mode) {
    if (!focused) return "Tag         : ";
    return insert_mode ? "Tag [I]     : " : "Tag [N]     : ";
}

static void tag_choices_add(TagChoices *tc, const char *tag) {
    if (!tc || !tag || !tag[0] || strcmp(tag, "none") == 0) return;
    for (int i = 0; i < tc->count; i++) {
        if (strcmp(tc->tags[i], tag) == 0) return;
    }
    if (tc->count >= MAX_TAG_CHOICES) return;
    snprintf(tc->tags[tc->count], MAX_TAG, "%s", tag);
    tc->count++;
}

static int tag_choice_cmp(const void *a, const void *b) {
    return strcmp((const char *)a, (const char *)b);
}

static void tag_choices_sync(TagChoices *tc, const char *tag) {
    tc->idx = 0;
    if (!tag || !tag[0] || strcmp(tag, "none") == 0) return;
    for (int i = 0; i < tc->count; i++) {
        if (strcmp(tc->tags[i], tag) == 0) {
            tc->idx = i;
            return;
        }
    }
}

static void tag_choices_build(TagChoices *tc, const AppState *app, const char *current) {
    memset(tc, 0, sizeof(*tc));
    snprintf(tc->tags[0], MAX_TAG, "none");
    tc->count = 1;
    tag_choices_add(tc, current);
    if (app) {
        for (int i = 0; i < app->tag_color_count; i++) {
            tag_choices_add(tc, app->tag_colors[i].tag);
        }
        for (int i = 0; i < app->utag_n; i++) {
            tag_choices_add(tc, app->utags[i]);
        }
        for (int i = 0; i < app->todo_count; i++) {
            tag_choices_add(tc, app->todos[i].tag);
        }
        for (int i = 0; i < app->dated_count; i++) {
            tag_choices_add(tc, app->dated[i].tag);
        }
        for (int i = 0; i < app->monthly_count; i++) {
            tag_choices_add(tc, app->monthly[i].tag);
        }
        for (int i = 0; i < app->rule_count; i++) {
            tag_choices_add(tc, app->rules[i].tag);
        }
    }
    if (tc->count > 1) {
        qsort(tc->tags + 1, (size_t)(tc->count - 1), sizeof(tc->tags[0]),
              tag_choice_cmp);
    }
    tag_choices_sync(tc, current);
}

static void tag_choice_apply(TextBuf *tb, int field_w, const TagChoices *tc) {
    textbuf_clear(tb);
    if (tc->idx > 0 && tc->idx < tc->count) {
        textbuf_insert_bytes(tb, tc->tags[tc->idx],
                             (int)strlen(tc->tags[tc->idx]), field_w);
    }
    textbuf_move_end(tb, field_w);
}

static void tag_choice_step(TagChoices *tc, int dir, TextBuf *tb, int field_w) {
    if (tc->count < 1) return;
    tc->idx = (tc->idx + dir + tc->count) % tc->count;
    tag_choice_apply(tb, field_w, tc);
}

static bool sched_mode_recurs(TaskSchedMode mode) {
    return mode >= SCHED_DAILY && mode <= SCHED_MONTHLY_REC;
}

/* Field layout:
 * 0: Text box
 * 1: Item type (< Task > / < Note >)
 * 2: Repeat mode (< ... >)
 * 3..M: Mode-specific date/weekday/day fields
 * M+1: Tag
 * M+2: Tag color
 * M+3: End date toggle (recurring only)
 * M+4..M+6: End date day/month/year (only when end date is enabled)
 */
static int sched_mode_field_count(TaskSchedMode mode) {
    switch (mode) {
    case SCHED_SIMPLE_TODO: return 3;
    case SCHED_ONCE_DATE:   return 6; /* + Day, Month, Year */
    case SCHED_ONCE_MONTH:  return 5; /* + Month, Year */
    case SCHED_DAILY:       return 3;
    case SCHED_WEEKDAYS:    return 5; /* + Weekdays, Week parity */
    case SCHED_MONTH_DAY:   return 5; /* + Day, Clamp */
    case SCHED_YEAR_DAY:    return 6; /* + Month, Day, Clamp */
    case SCHED_MONTHLY_REC: return 3;
    default:                return 3;
    }
}

static int sched_mode_rows(TaskSchedMode mode) {
    switch (mode) {
    case SCHED_SIMPLE_TODO: return 1;
    case SCHED_ONCE_DATE:   return 3;
    case SCHED_ONCE_MONTH:  return 2;
    case SCHED_DAILY:       return 1;
    case SCHED_WEEKDAYS:    return 4; /* days + parity + hint */
    case SCHED_MONTH_DAY:   return 3;
    case SCHED_YEAR_DAY:    return 3;
    case SCHED_MONTHLY_REC: return 1;
    default:                return 1;
    }
}

static int sched_extra_rows(const TaskForm *f) {
    int rows = 2; /* tag + color */
    if (sched_mode_recurs(f->mode)) {
        rows++; /* end toggle */
        if (date_is_valid(f->end_date)) rows++; /* combined end date row */
    }
    return rows;
}

static int task_form_field_count(const TaskForm *f) {
    int n = sched_mode_field_count(f->mode) + 2; /* tag + color */
    if (sched_mode_recurs(f->mode)) {
        n++; /* end toggle */
        if (date_is_valid(f->end_date)) n += 3; /* day + month + year */
    }
    return n;
}

static int sched_tag_field(const TaskForm *f) {
    return sched_mode_field_count(f->mode);
}

static int sched_color_field(const TaskForm *f) {
    return sched_tag_field(f) + 1;
}

static int sched_end_toggle_field(const TaskForm *f) {
    return sched_tag_field(f) + 2;
}

static int sched_end_day_field(const TaskForm *f) {
    return sched_tag_field(f) + 3;
}

static int tag_color_attr(int color) {
    static const int pairs[8] = {
        C_TAG1, C_TAG2, C_TAG3, C_TAG4, C_TAG5, C_TAG6, C_TAG7, C_TAG8
    };
    if (color < 1 || color > 8) return COLOR_PAIR(C_PEND) | A_BOLD;
    return COLOR_PAIR(pairs[color - 1]) | A_BOLD;
}

static const char *tag_color_name(int color) {
    static const char *names[9] = {
        "none", "green", "yellow", "cyan", "magenta",
        "red", "blue", "white", "blue-on-green"
    };
    if (color < 0 || color > 8) return "none";
    return names[color];
}

static void draw_sched_section(WINDOW *win, int base_y, int pw,
                               const TaskForm *f, int focus_field, int wday_cur,
                               bool tag_insert) {
    wattron(win, COLOR_PAIR(C_BORDER) | A_DIM);
    mvwhline(win, base_y, 2, ACS_HLINE, pw - 4);
    wattroff(win, COLOR_PAIR(C_BORDER) | A_DIM);

    int y = base_y + 1;

    /* Field 1: Item type (< Task > vs < Note >) */
    int t_attr = (focus_field == 1) ? (COLOR_PAIR(C_SEL) | A_BOLD)
                                    : (f->is_note ? (COLOR_PAIR(C_BONGO) | A_BOLD)
                                                  : (COLOR_PAIR(C_GREEN) | A_BOLD));
    mvwprintw(win, y++, 3, "Item type   : ");
    wattron(win, t_attr);
    wprintw(win, " < %-18s > ", f->is_note ? "Note (bottom)" : "Task");
    wattroff(win, t_attr);

    /* Field 2: Repeat mode */
    int m_attr = (focus_field == 2) ? (COLOR_PAIR(C_SEL) | A_BOLD)
                                    : (COLOR_PAIR(C_PEND) | A_BOLD);
    mvwprintw(win, y, 3, "Repeat mode : ");
    wattron(win, m_attr);
    wprintw(win, " < %-18s > ", sched_mode_label(f->mode, f->is_note));
    wattroff(win, m_attr);
    y += 2;

    if (f->mode == SCHED_SIMPLE_TODO) {
        wattron(win, COLOR_PAIR(C_GREEN));
        mvwprintw(win, y, 3, "%s",
                  f->is_note ? "Undated note at the bottom of 4:Todos (z:hide/show)."
                             : "Simple undated task (appears in 4:Todos).");
        wattroff(win, COLOR_PAIR(C_GREEN));
    } else if (f->mode == SCHED_ONCE_DATE) {
        int a3 = (focus_field == 3) ? (COLOR_PAIR(C_SEL) | A_BOLD) : (COLOR_PAIR(C_PEND) | A_BOLD);
        int a4 = (focus_field == 4) ? (COLOR_PAIR(C_SEL) | A_BOLD) : (COLOR_PAIR(C_PEND) | A_BOLD);
        int a5 = (focus_field == 5) ? (COLOR_PAIR(C_SEL) | A_BOLD) : (COLOR_PAIR(C_PEND) | A_BOLD);

        mvwprintw(win, y, 3, "Day         : ");
        wattron(win, a3);
        wprintw(win, " < %02d > ", f->target_date.day);
        wattroff(win, a3);
        wprintw(win, " (%s)", date_weekday_short(date_weekday(f->target_date)));

        mvwprintw(win, y + 1, 3, "Month       : ");
        wattron(win, a4);
        wprintw(win, " < %02d (%-9s) > ", f->target_date.month,
                date_month_name(f->target_date.month));
        wattroff(win, a4);

        mvwprintw(win, y + 2, 3, "Year        : ");
        wattron(win, a5);
        wprintw(win, " < %04d > ", f->target_date.year);
        wattroff(win, a5);
    } else if (f->mode == SCHED_ONCE_MONTH) {
        int a3 = (focus_field == 3) ? (COLOR_PAIR(C_SEL) | A_BOLD) : (COLOR_PAIR(C_PEND) | A_BOLD);
        int a4 = (focus_field == 4) ? (COLOR_PAIR(C_SEL) | A_BOLD) : (COLOR_PAIR(C_PEND) | A_BOLD);

        mvwprintw(win, y, 3, "Month       : ");
        wattron(win, a3);
        wprintw(win, " < %02d (%-9s) > ", f->target_date.month,
                date_month_name(f->target_date.month));
        wattroff(win, a3);

        mvwprintw(win, y + 1, 3, "Year        : ");
        wattron(win, a4);
        wprintw(win, " < %04d > ", f->target_date.year);
        wattroff(win, a4);
    } else if (f->mode == SCHED_DAILY) {
        wattron(win, COLOR_PAIR(C_GREEN));
        mvwprintw(win, y, 3, "Repeats automatically every single day.");
        wattroff(win, COLOR_PAIR(C_GREEN));
    } else if (f->mode == SCHED_MONTHLY_REC) {
        wattron(win, COLOR_PAIR(C_GREEN));
        mvwprintw(win, y, 3, "Repeats automatically in 3:Month every month.");
        wattroff(win, COLOR_PAIR(C_GREEN));
    } else if (f->mode == SCHED_WEEKDAYS) {
        mvwprintw(win, y, 3, "Weekdays    :");
        int x = 3;
        for (int d = 0; d < 7; d++) {
            bool on = (f->weekday_mask & (1U << d)) != 0;
            bool focus = (focus_field == 3 && wday_cur == d);
            int a = focus ? (COLOR_PAIR(C_SEL) | A_BOLD)
                          : (on ? (COLOR_PAIR(C_GREEN) | A_BOLD) : A_DIM);
            wattron(win, a);
            mvwprintw(win, y + 1, x, "[%c]%s", on ? 'x' : ' ', date_weekday_short(d));
            wattroff(win, a);
            x += 7;
        }

        static const char *parity_labels[3] = { "Any", "Odd", "Even" };
        int pi = (int)f->week_parity;
        if (pi < WEEK_PARITY_ANY || pi > WEEK_PARITY_EVEN) pi = WEEK_PARITY_ANY;
        int a4 = (focus_field == 4) ? (COLOR_PAIR(C_SEL) | A_BOLD)
                                    : (COLOR_PAIR(C_PEND) | A_BOLD);
        mvwprintw(win, y + 2, 3, "Weeks       : ");
        wattron(win, a4);
        wprintw(win, " < %-4s > ", parity_labels[pi]);
        wattroff(win, a4);

        int iso_wk = date_iso_week(date_today());
        if (pw > 66) {
            wattron(win, A_DIM);
            wprintw(win, " ISO week %d: %s (this week)", iso_wk, (iso_wk & 1) ? "odd" : "even");
            wattroff(win, A_DIM);
        }

        wattron(win, A_DIM);
        mvwprintw(win, y + 3, 3, "Space:toggle day   a:Mon-Fri   w:Sat-Sun   Left/Right:week parity");
        wattroff(win, A_DIM);
    } else if (f->mode == SCHED_MONTH_DAY) {
        int a3 = (focus_field == 3) ? (COLOR_PAIR(C_SEL) | A_BOLD) : (COLOR_PAIR(C_PEND) | A_BOLD);
        int a4 = (focus_field == 4) ? (COLOR_PAIR(C_SEL) | A_BOLD) : (COLOR_PAIR(C_GREEN));

        mvwprintw(win, y, 3, "Day of month: ");
        wattron(win, a3);
        wprintw(win, " < %2d > ", f->day);
        wattroff(win, a3);

        mvwprintw(win, y + 2, 3, "Short months: ");
        wattron(win, a4);
        wprintw(win, " [%c] Clamp to last day (e.g. 31 -> Feb 28) ",
                f->clamp_short_month ? 'x' : ' ');
        wattroff(win, a4);
    } else if (f->mode == SCHED_YEAR_DAY) {
        int a3 = (focus_field == 3) ? (COLOR_PAIR(C_SEL) | A_BOLD) : (COLOR_PAIR(C_PEND) | A_BOLD);
        int a4 = (focus_field == 4) ? (COLOR_PAIR(C_SEL) | A_BOLD) : (COLOR_PAIR(C_PEND) | A_BOLD);
        int a5 = (focus_field == 5) ? (COLOR_PAIR(C_SEL) | A_BOLD) : (COLOR_PAIR(C_GREEN));

        mvwprintw(win, y, 3, "Month       : ");
        wattron(win, a3);
        wprintw(win, " < %02d (%-9s) > ", f->month, date_month_name(f->month));
        wattroff(win, a3);

        mvwprintw(win, y + 1, 3, "Day         : ");
        wattron(win, a4);
        wprintw(win, " < %02d > ", f->day);
        wattroff(win, a4);

        mvwprintw(win, y + 2, 3, "Leap day    : ");
        wattron(win, a5);
        wprintw(win, " [%c] Feb 29 -> Feb 28 on non-leap years ",
                f->clamp_short_month ? 'x' : ' ');
        wattroff(win, a5);
    }

    y += sched_mode_rows(f->mode);

    int tag_i   = sched_tag_field(f);
    int color_i = sched_color_field(f);
    const char *tag_value = (f->tag[0] && strcmp(f->tag, "none") != 0) ? f->tag : "none";

    int tag_attr = (focus_field == tag_i) ? (int)(COLOR_PAIR(C_SEL) | A_BOLD)
                                           : tag_color_attr(f->tag_color);
    mvwprintw(win, y, FORM_LABEL_X, "%s", tag_field_label(focus_field == tag_i, tag_insert));
    wattron(win, tag_attr);
    wprintw(win, " < %-*.*s > ", TAG_FIELD_W, TAG_FIELD_W, tag_value);
    wattroff(win, tag_attr);

    int color_attr = (focus_field == color_i) ? (int)(COLOR_PAIR(C_SEL) | A_BOLD)
                                               : tag_color_attr(f->tag_color);
    mvwprintw(win, y + 1, FORM_LABEL_X, "Tag color   : ");
    wattron(win, color_attr);
    wprintw(win, " < %-13s > ", tag_color_name(f->tag_color));
    wattroff(win, color_attr);

    if (sched_mode_recurs(f->mode)) {
        int toggle_i = sched_end_toggle_field(f);
        mvwprintw(win, y + 2, FORM_LABEL_X, "End rule    : ");
        wattron(win, (focus_field == toggle_i) ? (COLOR_PAIR(C_SEL) | A_BOLD)
                                                : (COLOR_PAIR(C_PEND) | A_BOLD));
        wprintw(win, " < %-3s > ", date_is_valid(f->end_date) ? "yes" : "no");
        wattroff(win, (focus_field == toggle_i) ? (COLOR_PAIR(C_SEL) | A_BOLD)
                                                 : (COLOR_PAIR(C_PEND) | A_BOLD));

        if (date_is_valid(f->end_date)) {
            int day_i   = sched_end_day_field(f);
            int month_i = day_i + 1;
            int year_i  = day_i + 2;
            int ad = (focus_field == day_i)   ? (COLOR_PAIR(C_SEL) | A_BOLD)
                                               : (COLOR_PAIR(C_PEND) | A_BOLD);
            int am = (focus_field == month_i) ? (COLOR_PAIR(C_SEL) | A_BOLD)
                                               : (COLOR_PAIR(C_PEND) | A_BOLD);
            int ay = (focus_field == year_i)  ? (COLOR_PAIR(C_SEL) | A_BOLD)
                                               : (COLOR_PAIR(C_PEND) | A_BOLD);

            mvwprintw(win, y + 3, FORM_LABEL_X, "End date    : ");
            wattron(win, ad);
            wprintw(win, " < %02d > ", f->end_date.day);
            wattroff(win, ad);
            wattron(win, am);
            wprintw(win, " < %-9s > ", date_month_name(f->end_date.month));
            wattroff(win, am);
            wattron(win, ay);
            wprintw(win, " < %04d > ", f->end_date.year);
            wattroff(win, ay);
        }
    }
}

static void handle_sched_field_input(TaskForm *f, int *focus_field, int *wday_cur,
                                     int rc, wint_t wch,
                                     bool *finished, bool *cancelled) {
    int nfields = task_form_field_count(f);

    if (rc != KEY_CODE_YES) {
        if (wch == 27) { *cancelled = true; *finished = true; return; }
        if (wch == L'\n' || wch == L'\r') { *finished = true; return; }
        if (wch == L'\t') {
            *focus_field = (*focus_field + 1) % nfields;
            return;
        }
    } else {
        if (wch == KEY_ENTER) { *finished = true; return; }
        if (wch == KEY_BTAB) {
            *focus_field = (*focus_field - 1 + nfields) % nfields;
            return;
        }
        if (wch == KEY_UP) {
            (*focus_field)--;
            return;
        }
        if (wch == KEY_DOWN) {
            if (*focus_field < nfields - 1) (*focus_field)++;
            return;
        }
    }

    if (rc != KEY_CODE_YES && (wch == L'k' || wch == L'j')) {
        if (wch == L'k') (*focus_field)--;
        else if (*focus_field < nfields - 1) (*focus_field)++;
        return;
    }

    int dir = 0;
    if ((rc == KEY_CODE_YES && wch == KEY_LEFT)  || (rc == OK && wch == L'h')) dir = -1;
    if ((rc == KEY_CODE_YES && wch == KEY_RIGHT) || (rc == OK && wch == L'l')) dir = 1;
    bool toggle = (rc == OK && wch == L' ');

    if (*focus_field == 1 && (dir != 0 || toggle)) {
        f->is_note = !f->is_note;
        return;
    }

    if (*focus_field == 2 && dir != 0) {
        int nm = ((int)f->mode + dir + SCHED_MODE_COUNT) % SCHED_MODE_COUNT;
        f->mode = (TaskSchedMode)nm;
        return;
    }

    if (f->mode == SCHED_ONCE_DATE) {
        if (*focus_field == 3 && dir != 0) f->target_date = date_add_days(f->target_date, dir);
        if (*focus_field == 4 && dir != 0) f->target_date = date_add_months(f->target_date, dir);
        if (*focus_field == 5 && dir != 0) f->target_date = date_add_months(f->target_date, dir * 12);
    } else if (f->mode == SCHED_ONCE_MONTH) {
        if (*focus_field == 3 && dir != 0) f->target_date = date_add_months(f->target_date, dir);
        if (*focus_field == 4 && dir != 0) f->target_date = date_add_months(f->target_date, dir * 12);
    } else if (f->mode == SCHED_WEEKDAYS && *focus_field == 3) {
        if (dir != 0) {
            *wday_cur = (*wday_cur + dir + 7) % 7;
        } else if (toggle) {
            f->weekday_mask ^= (1U << *wday_cur);
        } else if (rc == OK && (wch == L'a' || wch == L'A')) {
            f->weekday_mask = 0x1FU;
        } else if (rc == OK && (wch == L'w' || wch == L'W')) {
            f->weekday_mask = 0x60U;
        }
    } else if (f->mode == SCHED_WEEKDAYS && *focus_field == 4) {
        if (dir != 0) {
            f->week_parity = (WeekParity)(((int)f->week_parity + dir + 3) % 3);
        } else if (toggle) {
            f->week_parity = (WeekParity)(((int)f->week_parity + 1) % 3);
        }
    } else if (f->mode == SCHED_MONTH_DAY) {
        if (*focus_field == 3 && dir != 0) {
            f->day += dir;
            if (f->day < 1)  f->day = 31;
            if (f->day > 31) f->day = 1;
        } else if (*focus_field == 4 && (toggle || dir != 0)) {
            f->clamp_short_month = !f->clamp_short_month;
        }
    } else if (f->mode == SCHED_YEAR_DAY) {
        if (*focus_field == 3 && dir != 0) {
            f->month += dir;
            if (f->month < 1)  f->month = 12;
            if (f->month > 12) f->month = 1;
            int max_d = date_days_in_month(2024, f->month);
            if (f->day > max_d) f->day = max_d;
        } else if (*focus_field == 4 && dir != 0) {
            int max_d = date_days_in_month(2024, f->month);
            f->day += dir;
            if (f->day < 1)     f->day = max_d;
            if (f->day > max_d) f->day = 1;
        } else if (*focus_field == 5 && (toggle || dir != 0)) {
            f->clamp_short_month = !f->clamp_short_month;
        }
    }

    int tag_i   = sched_tag_field(f);
    int color_i = sched_color_field(f);
    if (*focus_field == color_i && (dir != 0 || toggle)) {
        int step = (dir != 0) ? dir : 1;
        f->tag_color = (f->tag_color + step + 9) % 9;
        f->tag_color_touched = true;
        return;
    }
    (void)tag_i;

    if (sched_mode_recurs(f->mode)) {
        int toggle_i = sched_end_toggle_field(f);
        if (*focus_field == toggle_i && (dir != 0 || toggle)) {
            if (date_is_valid(f->end_date)) {
                f->end_date = date_make(0, 0, 0);
            } else {
                f->end_date = date_add_days(date_today(), 30);
            }
            return;
        }

        if (date_is_valid(f->end_date)) {
            int day_i = sched_end_day_field(f);
            if (*focus_field == day_i && dir != 0) {
                int dim = date_days_in_month(f->end_date.year, f->end_date.month);
                f->end_date.day += dir;
                if (f->end_date.day < 1)      f->end_date.day = dim;
                if (f->end_date.day > dim)    f->end_date.day = 1;
            } else if (*focus_field == day_i + 1 && dir != 0) {
                f->end_date = date_add_months(f->end_date, dir);
            } else if (*focus_field == day_i + 2 && dir != 0) {
                f->end_date = date_add_months(f->end_date, dir * 12);
            }
        }
    }
}

static void paste_from_clipboard(TextBuf *tb, int field_w, bool allow_newline) {
    char clip[MAX_LINE * 2];
    int n = ui_read_clipboard(clip, sizeof(clip));
    if (n > 0) {
        textbuf_insert_paste(tb, clip, n, field_w, allow_newline);
    }
}

static void paste_from_bracketed(WINDOW *win, TextBuf *tb, int field_w, bool allow_newline) {
    char clip[MAX_LINE * 2];
    int n = ui_read_bracketed_paste(win, clip, sizeof(clip));
    if (n > 0) {
        textbuf_insert_paste(tb, clip, n, field_w, allow_newline);
    }
}

static void handle_tag_field_input(WINDOW *win, TextBuf *tb, int field_w,
                                   int *focus_field, int nfields,
                                   TagChoices *tc, bool *insert_mode,
                                   int rc, wint_t wch,
                                   bool *finished, bool *cancelled) {
    if (*insert_mode) {
        if (rc == KEY_CODE_YES) {
            switch (wch) {
            case KEY_CTRL_V:
                paste_from_clipboard(tb, field_w, false);
                break;
            case KEY_BRACKET_PASTE_START:
                paste_from_bracketed(win, tb, field_w, false);
                break;
            case KEY_ENTER:     *finished = true;              break;
            case KEY_UP:
                if (*focus_field > 0) {
                    (*focus_field)--;
                    *insert_mode = false;
                }
                break;
            case KEY_DOWN:
                if (*focus_field + 1 < nfields) {
                    (*focus_field)++;
                    *insert_mode = false;
                }
                break;
            case KEY_LEFT:      textbuf_move_left(tb, field_w);  break;
            case KEY_RIGHT:     textbuf_move_right(tb, field_w); break;
            case KEY_HOME:      textbuf_move_home(tb, field_w);  break;
            case KEY_END:       textbuf_move_end(tb, field_w);   break;
            case KEY_BACKSPACE: textbuf_backspace(tb, field_w);  break;
            case KEY_DC:        textbuf_delete_at(tb, field_w);  break;
            case KEY_BTAB:
                *focus_field = (*focus_field - 1 + nfields) % nfields;
                *insert_mode = false;
                break;
            default:
                break;
            }
            return;
        }
        if (rc != OK) return;

        if (wch == 27) {
            *insert_mode = false;
            tag_choices_sync(tc, tb->buf);
        } else if (wch == L'\r' || wch == L'\n') {
            *finished = true;
        } else if (wch == L'\t') {
            *focus_field = (*focus_field + 1) % nfields;
            *insert_mode = false;
        } else if (wch == 127 || wch == L'\b' || wch == 8) {
            textbuf_backspace(tb, field_w);
        } else if (wch == 1) {
            textbuf_move_home(tb, field_w);
        } else if (wch == 5) {
            textbuf_move_end(tb, field_w);
        } else if (wch == 21) {
            textbuf_clear(tb);
        } else if (wch == 22) {
            paste_from_clipboard(tb, field_w, false);
        } else if (wch == 23) {
            textbuf_delete_word_back(tb, field_w);
        } else if (iswprint((wint_t)wch) || wcwidth((wchar_t)wch) > 0) {
            textbuf_insert_wchar(tb, (wchar_t)wch, field_w);
        }
        return;
    }

    if (rc == KEY_CODE_YES) {
        switch (wch) {
        case KEY_ENTER: *finished = true; break;
        case KEY_UP:
            if (*focus_field > 0) (*focus_field)--;
            break;
        case KEY_DOWN:
            if (*focus_field + 1 < nfields) (*focus_field)++;
            break;
        case KEY_LEFT:  tag_choice_step(tc, -1, tb, field_w); break;
        case KEY_RIGHT: tag_choice_step(tc,  1, tb, field_w); break;
        case KEY_BTAB:
            *focus_field = (*focus_field - 1 + nfields) % nfields;
            break;
        default:
            break;
        }
        return;
    }
    if (rc != OK) return;

    if (wch == 27) {
        *cancelled = true;
        *finished = true;
    } else if (wch == L'\r' || wch == L'\n') {
        *finished = true;
    } else if (wch == L'\t') {
        *focus_field = (*focus_field + 1) % nfields;
    } else if (wch == L'h') {
        tag_choice_step(tc, -1, tb, field_w);
    } else if (wch == L'l') {
        tag_choice_step(tc,  1, tb, field_w);
    } else if (wch == L'j') {
        if (*focus_field + 1 < nfields) (*focus_field)++;
    } else if (wch == L'k') {
        if (*focus_field > 0) (*focus_field)--;
    } else if (wch == L'i' || wch == L'a') {
        *insert_mode = true;
        textbuf_move_end(tb, field_w);
    }
}

static void handle_text_field_input(WINDOW *win, TextBuf *tb, int field_w, int *focus_field,
                                    int nfields, bool allow_newline, int rc, wint_t wch,
                                    bool *finished, bool *cancelled) {
    TextLine lines[MAX_WRAP_LINES];
    int nlines = textbuf_layout_lines(tb->buf, tb->len, field_w, lines, MAX_WRAP_LINES);
    int cur_line = 0, cur_col = 0;
    textbuf_pos_to_rc(tb, field_w, &cur_line, &cur_col);

    if (rc == KEY_CODE_YES) {
        switch (wch) {
        case KEY_CTRL_ENTER:
            if (allow_newline) textbuf_insert_newline(tb, field_w);
            else               *finished = true;
            break;
        case KEY_CTRL_V:
            paste_from_clipboard(tb, field_w, allow_newline);
            break;
        case KEY_BRACKET_PASTE_START:
            paste_from_bracketed(win, tb, field_w, allow_newline);
            break;
        case KEY_ENTER:     *finished = true;                break;
        case KEY_LEFT:      textbuf_move_left(tb, field_w);  break;
        case KEY_RIGHT:     textbuf_move_right(tb, field_w); break;
        case KEY_UP:        textbuf_move_up(tb, field_w);    break;
        case KEY_DOWN:
            if (cur_line < nlines - 1) {
                textbuf_move_down(tb, field_w);
            } else {
                *focus_field = 1;
            }
            break;
        case KEY_BTAB:
            *focus_field = nfields - 1;
            break;
        case KEY_HOME:      textbuf_move_home(tb, field_w);  break;
        case KEY_END:       textbuf_move_end(tb, field_w);   break;
        case KEY_BACKSPACE: textbuf_backspace(tb, field_w);  break;
        case KEY_DC:        textbuf_delete_at(tb, field_w);  break;
        case KEY_F(1):
            *cancelled = true;
            *finished = true;
            break;
        default:
            break;
        }
        return;
    }

    if (rc != OK) return;

    if (wch == 27) {
        *cancelled = true;
        *finished = true;
    } else if (wch == L'\r') {
        *finished = true;
    } else if (wch == L'\n') {
        /* With nonl(), '\n' (Ctrl+J / VTE Ctrl+Enter) inserts a newline in multiline fields */
        if (allow_newline) textbuf_insert_newline(tb, field_w);
        else               *finished = true;
    } else if (wch == L'\t') {
        *focus_field = 1;
    } else if (wch == 127 || wch == L'\b' || wch == 8) {
        textbuf_backspace(tb, field_w);
    } else if (wch == 1) {
        textbuf_move_home(tb, field_w);
    } else if (wch == 5) {
        textbuf_move_end(tb, field_w);
    } else if (wch == 21) {
        textbuf_clear(tb);
    } else if (wch == 22) {
        /* Ctrl+V (0x16): paste from system clipboard */
        paste_from_clipboard(tb, field_w, allow_newline);
    } else if (wch == 23) {
        textbuf_delete_word_back(tb, field_w);
    } else if (iswprint((wint_t)wch) || wcwidth((wchar_t)wch) > 0) {
        textbuf_insert_wchar(tb, (wchar_t)wch, field_w);
    }
}

static int calc_task_popup_height(const TaskForm *f, int text_rows, int screen_rows) {
    if (text_rows < 1) text_rows = 1;
    if (text_rows > 5) text_rows = 5;
    int extra = sched_mode_rows(f->mode) + sched_extra_rows(f);
    int ph = text_rows + extra + 10;
    if (ph > screen_rows - 2) ph = screen_rows - 2;
    if (ph < 15) ph = 15;
    return ph;
}

static int task_form_sched_base(const TaskForm *f, int ph) {
    int base = ph - 6 - sched_mode_rows(f->mode) - sched_extra_rows(f);
    if (base < 4) base = 4;
    return base;
}

bool popup_edit_task_form(const char *title, TaskForm *form, const AppState *app) {
    if (!form) return false;

    int rows = 0, cols = 0;
    getmaxyx(stdscr, rows, cols);
    int pw = (cols < 76) ? cols - 4 : 76;
    if (pw < 38 || rows < 16) return false;

    TaskForm draft = *form;
    if (!date_is_valid(draft.target_date)) draft.target_date = date_today();
    if (draft.month < 1 || draft.month > 12) draft.month = draft.target_date.month;
    if (draft.day < 1 || draft.day > 31)     draft.day   = draft.target_date.day;
    if (draft.week_parity < WEEK_PARITY_ANY || draft.week_parity > WEEK_PARITY_EVEN) {
        draft.week_parity = WEEK_PARITY_ANY;
    }
    if ((draft.weekday_mask & 0x7FU) == 0) {
        draft.weekday_mask = (1U << date_weekday(draft.target_date));
    }
    if (draft.tag_color < 0 || draft.tag_color > 8) draft.tag_color = 0;
    if (strcmp(draft.tag, "none") == 0) draft.tag[0] = '\0';

    int field_w = pw - 7;
    TextBuf tb;
    textbuf_init(&tb, draft.text, (int)sizeof(draft.text));
    int init_r = 0, init_c = 0;
    textbuf_pos_to_rc(&tb, field_w, &init_r, &init_c);
    tb.pref_col = init_c;

    TextBuf tag_tb;
    textbuf_init(&tag_tb, draft.tag, (int)sizeof(draft.tag));

    TagChoices tag_choices;
    tag_choices_build(&tag_choices, app, draft.tag);
    bool tag_insert = false;

    TextLine lines[MAX_WRAP_LINES];
    int nlines = textbuf_layout_lines(tb.buf, tb.len, field_w, lines, MAX_WRAP_LINES);
    int ph = calc_task_popup_height(&draft, nlines, rows);
    int px = (cols - pw) / 2;
    int py = (rows - ph) / 2;

    WINDOW *win = newwin(ph, pw, py, px);
    if (!win) return false;
    enable_popup_keys(win);

    int scroll_top  = 0;
    int focus_field = 0;
    int wday_cur    = date_weekday(draft.target_date);
    bool finished   = false;
    bool cancelled  = false;
    bool force_clear = false;
    int prev_focus  = -1;

    while (!finished) {
        int nfields = task_form_field_count(&draft);
        if (focus_field >= nfields) focus_field = nfields - 1;
        if (focus_field < 0)        focus_field = 0;

        int tag_i = sched_tag_field(&draft);
        if (focus_field != prev_focus) {
            if (focus_field == tag_i) {
                tag_insert = false;
                tag_choices_sync(&tag_choices, draft.tag);
            }
            prev_focus = focus_field;
        }
        if (focus_field == tag_i && !draft.tag_color_touched && app) {
            draft.tag_color = planner_tag_color_get(app, draft.tag);
        }

        if (force_clear) {
            wclear(win);
            force_clear = false;
        } else {
            werase(win);
        }
        wattron(win, COLOR_PAIR(C_BORDER) | A_BOLD);
        box(win, 0, 0);
        wattroff(win, COLOR_PAIR(C_BORDER) | A_BOLD);

        wattron(win, COLOR_PAIR(C_TOPBAR) | A_BOLD);
        mvwprintw(win, 0, 2, " %.*s ", pw - 6, title ? title : "Task");
        wattroff(win, COLOR_PAIR(C_TOPBAR) | A_BOLD);

        wattron(win, A_DIM);
        mvwprintw(win, 2, 3, "%s (Ctrl+Enter:new line, Ctrl+V:paste, Tab:options):",
                  draft.is_note ? "Note text" : "Task text");
        wattroff(win, A_DIM);

        int sched_base_y = task_form_sched_base(&draft, ph);
        int cur_y = 3, cur_x = 5;
        popup_draw_textbuf(win, 3, sched_base_y - 1, field_w,
                           &tb, focus_field == 0, &scroll_top, &cur_y, &cur_x);

        draw_sched_section(win, sched_base_y, pw, &draft, focus_field, wday_cur,
                           tag_insert);

        const char *hint =
            "Tab/Up/Down:field  Left/Right:type/mode/date  Enter:save  Esc:cancel";
        if (focus_field == tag_i) {
            hint = tag_insert
                ? "Tag [I]: type  Esc:normal  Tab:field  Enter:save"
                : "Tag [N]: h/l:pick  i:type  Tab:field  Enter:save  Esc:cancel";
        }
        wattron(win, A_DIM);
        mvwprintw(win, ph - 2, 3, "%.*s", pw - 6, hint);
        wattroff(win, A_DIM);

        if (focus_field == 0) {
            curs_set(1);
            wmove(win, cur_y, cur_x);
        } else if (focus_field == tag_i) {
            if (tag_insert) {
                int tr = 0, tc = 0;
                textbuf_pos_to_rc(&tag_tb, TAG_FIELD_W, &tr, &tc);
                int tag_y = sched_base_y + 4 + sched_mode_rows(draft.mode);
                int tag_x = FORM_LABEL_X + (int)strlen(tag_field_label(true, true)) + 3 + tc;
                if (tag_x > FORM_LABEL_X + (int)strlen(tag_field_label(true, true)) + 3 + TAG_FIELD_W) {
                    tag_x = FORM_LABEL_X + (int)strlen(tag_field_label(true, true)) + 3 + TAG_FIELD_W;
                }
                curs_set(1);
                wmove(win, tag_y, tag_x);
            } else {
                curs_set(0);
            }
        } else {
            curs_set(0);
        }
        wrefresh(win);

        wint_t wch = 0;
        int rc = wget_wch(win, &wch);
        if (rc == KEY_CODE_YES && wch == KEY_RESIZE) {
            getmaxyx(stdscr, rows, cols);
            pw = (cols < 76) ? cols - 4 : 76;
            if (pw < 38) pw = 38;
            field_w = pw - 7;
            nlines = textbuf_layout_lines(tb.buf, tb.len, field_w, lines, MAX_WRAP_LINES);
            ph = calc_task_popup_height(&draft, nlines, rows);
            px = (cols - pw) / 2;
            py = (rows - ph) / 2;
            delwin(win);
            ui_repaint_background();
            win = newwin(ph, pw, py, px);
            if (!win) { cancelled = true; break; }
            enable_popup_keys(win);
            force_clear = true;
            continue;
        }
        if (rc == OK && wch == 3) {
            cancelled = true;
            break;
        }

        if (focus_field == 0) {
            handle_text_field_input(win, &tb, field_w, &focus_field, nfields, true,
                                    rc, wch, &finished, &cancelled);
        } else if (focus_field == tag_i) {
            handle_tag_field_input(win, &tag_tb, TAG_FIELD_W, &focus_field, nfields,
                                   &tag_choices, &tag_insert,
                                   rc, wch, &finished, &cancelled);
        } else if ((rc == OK && wch == 22) ||
                   (rc == KEY_CODE_YES && (wch == KEY_CTRL_V || wch == KEY_BRACKET_PASTE_START))) {
            focus_field = 0;
            handle_text_field_input(win, &tb, field_w, &focus_field, nfields, true,
                                    rc, wch, &finished, &cancelled);
        } else {
            handle_sched_field_input(&draft, &focus_field, &wday_cur,
                                     rc, wch, &finished, &cancelled);
        }

        if (finished) break;

        int new_lines = textbuf_layout_lines(tb.buf, tb.len, field_w, lines, MAX_WRAP_LINES);
        int new_ph = calc_task_popup_height(&draft, new_lines, rows);
        if (new_ph != ph) {
            ph = new_ph;
            py = (rows - ph) / 2;
            delwin(win);
            ui_repaint_background();
            win = newwin(ph, pw, py, px);
            if (!win) { cancelled = true; break; }
            enable_popup_keys(win);
            force_clear = true;
        }
    }

    curs_set(0);
    if (win) delwin(win);
    ui_repaint_background();
    flush_pending_input();

    if (cancelled || tb.len == 0) return false;
    if (draft.mode == SCHED_WEEKDAYS && (draft.weekday_mask & 0x7FU) == 0) {
        draft.weekday_mask = (1U << wday_cur);
    }
    *form = draft;
    return true;
}

static int simple_popup_height(int field_rows, int screen_rows) {
    if (field_rows < 1) field_rows = 1;
    int ph = field_rows + 7;
    if (ph > screen_rows - 2) ph = screen_rows - 2;
    if (ph < 8) ph = 8;
    return ph;
}

bool popup_edit_text(const char *title, const char *hint,
                     char *out, int maxlen, bool allow_empty) {
    if (!out || maxlen < 2) return false;

    int rows = 0, cols = 0;
    getmaxyx(stdscr, rows, cols);
    int pw = (cols < 74) ? cols - 4 : 74;
    if (pw < 22 || rows < 9) return false;

    char backup[MAX_LINE];
    snprintf(backup, sizeof(backup), "%.*s", maxlen - 1, out);

    int field_w = pw - 7;
    TextBuf tb;
    textbuf_init(&tb, out, maxlen);
    int init_r = 0, init_c = 0;
    textbuf_pos_to_rc(&tb, field_w, &init_r, &init_c);
    tb.pref_col = init_c;

    TextLine lines[MAX_WRAP_LINES];
    int nlines = textbuf_layout_lines(tb.buf, tb.len, field_w, lines, MAX_WRAP_LINES);
    int ph = simple_popup_height(nlines, rows);
    int px = (cols - pw) / 2;
    int py = (rows - ph) / 2;

    WINDOW *win = newwin(ph, pw, py, px);
    if (!win) return false;
    enable_popup_keys(win);
    curs_set(1);

    int scroll_top = 0;
    bool finished = false;
    bool cancelled = false;

    while (!finished) {
        werase(win);
        wattron(win, COLOR_PAIR(C_BORDER) | A_BOLD);
        box(win, 0, 0);
        wattroff(win, COLOR_PAIR(C_BORDER) | A_BOLD);

        wattron(win, COLOR_PAIR(C_TOPBAR) | A_BOLD);
        mvwprintw(win, 0, 2, " %.*s ", pw - 6, title ? title : "");
        wattroff(win, COLOR_PAIR(C_TOPBAR) | A_BOLD);

        if (hint && hint[0]) {
            wattron(win, A_DIM);
            mvwprintw(win, 2, 3, "%.*s", pw - 6, hint);
            wattroff(win, A_DIM);
        }
        wattron(win, A_DIM);
        mvwprintw(win, ph - 2, 3, "%.*s", pw - 6,
                  "Ctrl+V:paste  Arrows/Home/End:move  Enter:confirm  Esc:cancel");
        wattroff(win, A_DIM);

        int cur_y = 4, cur_x = 5;
        popup_draw_textbuf(win, 4, ph - 3, field_w, &tb, true, &scroll_top, &cur_y, &cur_x);
        wmove(win, cur_y, cur_x);
        wrefresh(win);

        wint_t wch = 0;
        int rc = wget_wch(win, &wch);
        if (rc == KEY_CODE_YES && wch == KEY_RESIZE) {
            getmaxyx(stdscr, rows, cols);
            pw = (cols < 74) ? cols - 4 : 74;
            if (pw < 22) pw = 22;
            field_w = pw - 7;
            nlines = textbuf_layout_lines(tb.buf, tb.len, field_w, lines, MAX_WRAP_LINES);
            ph = simple_popup_height(nlines, rows);
            px = (cols - pw) / 2;
            py = (rows - ph) / 2;
            delwin(win);
            ui_repaint_background();
            win = newwin(ph, pw, py, px);
            if (!win) { cancelled = true; break; }
            enable_popup_keys(win);
            continue;
        }
        if (rc == OK && wch == 3) {
            cancelled = true;
            break;
        }

        int dummy_focus = 0;
        handle_text_field_input(win, &tb, field_w, &dummy_focus, 1, false,
                                rc, wch, &finished, &cancelled);
        if (finished) break;

        int new_lines = textbuf_layout_lines(tb.buf, tb.len, field_w, lines, MAX_WRAP_LINES);
        int new_ph = simple_popup_height(new_lines, rows);
        if (new_ph != ph) {
            ph = new_ph;
            py = (rows - ph) / 2;
            delwin(win);
            ui_repaint_background();
            win = newwin(ph, pw, py, px);
            if (!win) { cancelled = true; break; }
            enable_popup_keys(win);
        }
    }

    curs_set(0);
    if (win) delwin(win);
    ui_repaint_background();
    flush_pending_input();

    if (cancelled) {
        snprintf(out, (size_t)maxlen, "%s", backup);
        return false;
    }
    if (!allow_empty && tb.len == 0) return false;
    return true;
}

bool popup_confirm(const char *title, const char *subtitle, bool allow_enter) {
    int rows = 0, cols = 0;
    getmaxyx(stdscr, rows, cols);
    int pw = (cols < 64) ? cols - 4 : 64;
    int ph = 7;
    if (pw < 24 || rows < ph + 2) return false;

    int px = (cols - pw) / 2;
    int py = (rows - ph) / 2;
    WINDOW *win = newwin(ph, pw, py, px);
    if (!win) return false;
    enable_popup_keys(win);

    werase(win);
    wattron(win, COLOR_PAIR(C_BORDER) | A_BOLD);
    box(win, 0, 0);
    wattroff(win, COLOR_PAIR(C_BORDER) | A_BOLD);

    wattron(win, COLOR_PAIR(C_TOPBAR) | A_BOLD);
    mvwprintw(win, 0, 2, " Confirm ");
    wattroff(win, COLOR_PAIR(C_TOPBAR) | A_BOLD);

    wattron(win, COLOR_PAIR(C_PEND) | A_BOLD);
    mvwprintw(win, 2, 3, "%.*s", pw - 6, title ? title : "Are you sure?");
    wattroff(win, COLOR_PAIR(C_PEND) | A_BOLD);

    if (subtitle && subtitle[0]) {
        wattron(win, COLOR_PAIR(C_PIN) | A_BOLD);
        mvwprintw(win, 3, 3, "%.*s", pw - 6, subtitle);
        wattroff(win, COLOR_PAIR(C_PIN) | A_BOLD);
    }

    wattron(win, A_DIM);
    if (allow_enter) {
        mvwprintw(win, ph - 2, 3, "%.*s", pw - 6,
                  "Press [Enter] or [y] to confirm, [n] or [Esc] to cancel");
    } else {
        mvwprintw(win, ph - 2, 3, "%.*s", pw - 6,
                  "Press [y] to confirm ALL, [n] or [Esc] to cancel");
    }
    wattroff(win, A_DIM);
    wrefresh(win);

    bool confirmed = false;
    while (1) {
        int ch = wgetch(win);
        if (ch == 'y' || ch == 'Y') {
            confirmed = true;
            break;
        }
        if (ch == '\n' || ch == '\r' || ch == KEY_ENTER) {
            confirmed = allow_enter;
            break;
        }
        if (ch == 'n' || ch == 'N' || ch == 27 || ch == 'q' || ch == 3) {
            confirmed = false;
            break;
        }
    }

    delwin(win);
    ui_repaint_background();
    flush_pending_input();
    return confirmed;
}

typedef struct {
    bool is_hdr;
    char text[160];
} HelpRow;

static int build_help_rows(int inner_w, HelpRow *out, int max_out) {
    static const char *help_lines[] = {
        "Tabs, Calendar & Navigation:",
        "  h / l, Left/Right  Switch tabs: 1:Daily / 2:Days / 3:Month / 4:Todos / 5:Rules",
        "  Tab, F1 - F5       Cycle or jump to tab 1..5 (resets active #tag filter)",
        "  c                  Open Calendar (/:go to date, t:today, n:add, Enter:open)",
        "  Tab (in Calendar)  Toggle Month/Year mode (h/l, <-/->: month, k/j, Up/Dn: year)",
        "  j / k, Up / Down   Move selection up / down (PgUp / PgDn, g / G, Home / End)",
        "",
        "Tasks, Notes & Filtering:",
        "  n / e              Create / Edit item (choose Task or Note + Repeat schedule)",
        "  Repeat: Days/Week  Days of Week can repeat every, odd or even ISO week",
        "  z / Z (Shift+z)    Hide/Show Notes / Expand/Collapse full Note text per tab",
        "  Enter              Read selected item (scrollable full text)",
        "  Space              Toggle done (ahead in 2:Days & 3:Month; ON/OFF in 5:Rules)",
        "  p / t              Toggle pin / Set or clear #tag",
        "  d / D              Delete selected (y: confirm) / Delete all in view (y only)",
        "  /                  Search text (or jump to date DD.MM / YYYY-MM-DD in 2:Days)",
        "  1-6, 0, Esc        Filter by #tag 1-6, show all tags, clear search & filters",
        "",
        "Inside Editor Window:",
        "  Ctrl+Enter         Insert a new line / paragraph break (multi-line notes!)",
        "  Ctrl+V             Paste text from clipboard (supports multi-line & UTF-8)",
        "  Enter / Esc        Save item / Cancel editing",
        "  Tag field          h/l: pick existing tag, i/a: type, Esc: normal mode",
        "  Arrows, Home/End   Move cursor across wrapped & multi-line text",
        "  Ctrl+W / Ctrl+U    Delete word back / Clear entire text field",
        "  Tab / Down         Move to Item type (<Task/Note>) & Repeat schedule options"
    };
    int n_src = (int)(sizeof(help_lines) / sizeof(help_lines[0]));
    if (inner_w < 20) inner_w = 20;

    int n = 0;
    for (int i = 0; i < n_src && n < max_out; i++) {
        const char *line = help_lines[i];
        if (!line[0]) {
            out[n].is_hdr  = false;
            out[n].text[0] = '\0';
            n++;
            continue;
        }
        bool hdr = (line[0] != ' ');
        Utf8Span spans[16];
        int nspans = utf8_wrap_spans(line, inner_w, spans, 16);
        for (int s = 0; s < nspans && n < max_out; s++) {
            out[n].is_hdr = hdr;
            size_t len = spans[s].len;
            if (s > 0 && !hdr) {
                if (len + 4 >= sizeof(out[n].text)) len = sizeof(out[n].text) - 5;
                memcpy(out[n].text, "    ", 4);
                memcpy(out[n].text + 4, line + spans[s].start, len);
                out[n].text[len + 4] = '\0';
            } else {
                if (len >= sizeof(out[n].text)) len = sizeof(out[n].text) - 1;
                memcpy(out[n].text, line + spans[s].start, len);
                out[n].text[len] = '\0';
            }
            n++;
        }
    }
    return n;
}

void popup_show_help(void) {
    int rows = 0, cols = 0;
    getmaxyx(stdscr, rows, cols);
    if (cols < 32 || rows < 10) return;

    int pw = (cols < 88) ? cols - 2 : 86;
    HelpRow hrows[96];
    int total = build_help_rows(pw - 6, hrows, 96);

    int ph = total + 5;
    if (ph > rows - 2) ph = rows - 2;
    if (ph < 10) ph = 10;

    int px = (cols - pw) / 2;
    int py = (rows - ph) / 2;
    WINDOW *win = newwin(ph, pw, py, px);
    if (!win) return;
    enable_popup_keys(win);

    int scroll = 0;
    while (1) {
        int avail = ph - 5;
        if (avail < 1) avail = 1;
        int max_scroll = (total > avail) ? (total - avail) : 0;
        if (scroll > max_scroll) scroll = max_scroll;
        if (scroll < 0) scroll = 0;

        werase(win);
        wattron(win, COLOR_PAIR(C_BORDER) | A_BOLD);
        box(win, 0, 0);
        wattroff(win, COLOR_PAIR(C_BORDER) | A_BOLD);

        wattron(win, COLOR_PAIR(C_TOPBAR) | A_BOLD);
        mvwprintw(win, 0, 2, " =^..^=  meowdo Keybindings ");
        wattroff(win, COLOR_PAIR(C_TOPBAR) | A_BOLD);

        for (int r = 0; r < avail && scroll + r < total; r++) {
            const HelpRow *hr = &hrows[scroll + r];
            if (!hr->text[0]) continue;
            if (hr->is_hdr) wattron(win, COLOR_PAIR(C_HDR) | A_BOLD);
            else            wattron(win, COLOR_PAIR(C_PEND));
            mvwaddstr(win, r + 2, 3, hr->text);
            if (hr->is_hdr) wattroff(win, COLOR_PAIR(C_HDR) | A_BOLD);
            else            wattroff(win, COLOR_PAIR(C_PEND));
        }

        wattron(win, A_DIM);
        if (max_scroll > 0) {
            mvwprintw(win, ph - 2, 3, "%.*s", pw - 6,
                      "j/k, Up/Down, PgUp/PgDn: scroll   |   q / Esc / Enter / ?: close");
            char pos_badge[48];
            snprintf(pos_badge, sizeof(pos_badge), "[%d-%d/%d]",
                     scroll + 1, scroll + avail, total);
            int bx = pw - (int)strlen(pos_badge) - 3;
            if (bx > 3) mvwprintw(win, 0, bx, "%s", pos_badge);
        } else {
            mvwprintw(win, ph - 2, 3, "%.*s", pw - 6,
                      "Press q, Esc, Enter, Space or ? to close...");
        }
        wattroff(win, A_DIM);
        wrefresh(win);

        int ch = wgetch(win);
        if (ch == KEY_RESIZE) {
            getmaxyx(stdscr, rows, cols);
            if (cols < 32 || rows < 10) break;
            pw = (cols < 88) ? cols - 2 : 86;
            total = build_help_rows(pw - 6, hrows, 96);
            ph = total + 5;
            if (ph > rows - 2) ph = rows - 2;
            if (ph < 10) ph = 10;
            px = (cols - pw) / 2;
            py = (rows - ph) / 2;
            delwin(win);
            ui_repaint_background();
            win = newwin(ph, pw, py, px);
            if (!win) break;
            enable_popup_keys(win);
            continue;
        }
        if (ch == 'j' || ch == KEY_DOWN) {
            scroll++;
        } else if (ch == 'k' || ch == KEY_UP) {
            scroll--;
        } else if (ch == KEY_NPAGE) {
            scroll += avail;
        } else if (ch == KEY_PPAGE) {
            scroll -= avail;
        } else if (ch == 'g' || ch == KEY_HOME) {
            scroll = 0;
        } else if (ch == 'G' || ch == KEY_END) {
            scroll = max_scroll;
        } else if (ch == KEY_BRACKET_PASTE_START) {
            char sink[256];
            ui_read_bracketed_paste(win, sink, sizeof(sink));
        } else if (ch == 'q' || ch == 'Q' || ch == '?' || ch == 27 || ch == 3 ||
                   ch == '\n' || ch == '\r' || ch == KEY_ENTER || ch == ' ') {
            break;
        }
    }

    if (win) delwin(win);
    ui_repaint_background();
    flush_pending_input();
}

void popup_show_reader(const char *title, const char *meta, const char *text) {
    int rows = 0, cols = 0;
    getmaxyx(stdscr, rows, cols);
    if (cols < 24 || rows < 8) return;

    const char *body = text ? text : "";
    size_t body_len_sz = strlen(body);
    if (body_len_sz > (size_t)INT_MAX - 2) return;
    int body_len = (int)body_len_sz;
    int max_spans = body_len + 2;
    Utf8Span *spans = malloc(sizeof(*spans) * (size_t)max_spans);
    if (!spans) return;

    WINDOW *win = NULL;
    int pw = 0, ph = 0, scroll = 0;
    int cached_w = -1;
    int total = 0;

    while (1) {
        if (!win) {
            pw = (cols > 100) ? 100 : cols - 2;
            if (pw < 24) pw = cols - 2;
            ph = rows - 2;
            if (ph < 6) ph = rows;
            win = newwin(ph, pw, (rows - ph) / 2, (cols - pw) / 2);
            if (!win) break;
            cached_w = -1;
            enable_popup_keys(win);
        }

        int inner_w = pw - 6;
        if (inner_w < 4) inner_w = 4;
        if (inner_w != cached_w) {
            total = utf8_wrap_spans(body, inner_w, spans, max_spans);
            cached_w = inner_w;
        }
        int avail = ph - 4;
        if (avail < 1) avail = 1;
        int max_scroll = (total > avail) ? (total - avail) : 0;
        if (scroll > max_scroll) scroll = max_scroll;
        if (scroll < 0) scroll = 0;

        werase(win);
        wattron(win, COLOR_PAIR(C_BORDER) | A_BOLD);
        box(win, 0, 0);
        wattroff(win, COLOR_PAIR(C_BORDER) | A_BOLD);

        wattron(win, COLOR_PAIR(C_TOPBAR) | A_BOLD);
        mvwprintw(win, 0, 2, "%.*s", pw - 4, title ? title : " =^..^=  Reader ");
        wattroff(win, COLOR_PAIR(C_TOPBAR) | A_BOLD);

        if (max_scroll > 0) {
            char pos_badge[64];
            int last = scroll + avail;
            if (last > total) last = total;
            snprintf(pos_badge, sizeof(pos_badge), "[%d-%d/%d]", scroll + 1, last, total);
            int bx = pw - (int)strlen(pos_badge) - 3;
            if (bx > 3) {
                wattron(win, A_DIM);
                mvwprintw(win, 0, bx, "%s", pos_badge);
                wattroff(win, A_DIM);
            }
        }

        if (meta && meta[0]) {
            char mbuf[256];
            utf8_trunc_to_width(meta, mbuf, sizeof(mbuf), pw - 6);
            wattron(win, COLOR_PAIR(C_HDR) | A_DIM);
            mvwprintw(win, 1, 3, "%s", mbuf);
            wattroff(win, COLOR_PAIR(C_HDR) | A_DIM);
        }

        for (int r = 0; r < avail && scroll + r < total; r++) {
            const Utf8Span *sp = &spans[scroll + r];
            int off = (int)sp->start;
            int n = (int)sp->len;
            if (off < 0 || off > body_len) continue;
            if (n > body_len - off) n = body_len - off;
            if (n > 0) mvwprintw(win, r + 2, 3, "%.*s", n, body + off);
        }

        wattron(win, A_DIM);
        if (max_scroll > 0) {
            mvwprintw(win, ph - 2, 3, "%.*s", pw - 6,
                      "j/k, Up/Down, PgUp/PgDn, Space: scroll   |   q / Esc / Enter: close");
        } else {
            mvwprintw(win, ph - 2, 3, "%.*s", pw - 6,
                      "q / Esc / Enter: close");
        }
        wattroff(win, A_DIM);
        wrefresh(win);

        int ch = wgetch(win);
        if (ch == KEY_RESIZE) {
            getmaxyx(stdscr, rows, cols);
            if (cols < 24 || rows < 8) break;
            delwin(win);
            win = NULL;
            ui_repaint_background();
            continue;
        }
        if (ch == 'j' || ch == KEY_DOWN || ch == KEY_SF) {
            scroll++;
        } else if (ch == 'k' || ch == KEY_UP || ch == KEY_SR) {
            scroll--;
        } else if (ch == KEY_NPAGE || ch == ' ') {
            scroll += avail;
        } else if (ch == KEY_PPAGE) {
            scroll -= avail;
        } else if (ch == 'g' || ch == KEY_HOME) {
            scroll = 0;
        } else if (ch == 'G' || ch == KEY_END) {
            scroll = max_scroll;
        } else if (ch == KEY_BRACKET_PASTE_START) {
            char sink[256];
            ui_read_bracketed_paste(win, sink, sizeof(sink));
        } else if (ch == 'q' || ch == 'Q' || ch == 27 ||
                   ch == '\n' || ch == '\r' || ch == KEY_ENTER) {
            break;
        }
    }

    free(spans);
    if (win) delwin(win);
    ui_repaint_background();
    flush_pending_input();
}
