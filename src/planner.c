#include "planner.h"
#include "date_utils.h"
#include "storage.h"
#include "utf8.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const AppState *g_sort_app = NULL;
static char g_search_low[MAX_LINE * 2] = "";

int planner_next_id(AppState *app) {
    if (app->next_id < 1 || app->next_id >= 1000000000) app->next_id = 1;
    return app->next_id++;
}

int planner_find_rule_by_id(const AppState *app, int rule_id) {
    if (rule_id <= 0) return -1;
    for (int i = 0; i < app->rule_count; i++) {
        if (app->rules[i].id == rule_id) return i;
    }
    return -1;
}

void planner_set_msg(AppState *app, const char *msg) {
    snprintf(app->smsg, sizeof(app->smsg), "%s", msg ? msg : "");
    app->smsg_ttl = 5;
}

bool planner_rule_matches_date(const RecurrenceRule *r, Date d) {
    if (!r || !r->enabled) return false;
    if (date_is_valid(r->end_date) && date_cmp(d, r->end_date) > 0) return false;
    switch (r->type) {
    case RULE_DAILY:
        return true;
    case RULE_WEEKDAYS: {
        int wd = date_weekday(d);
        if ((r->weekday_mask & (1U << wd)) == 0) return false;
        if (r->week_parity == WEEK_PARITY_ODD)  return (date_iso_week(d) & 1) != 0;
        if (r->week_parity == WEEK_PARITY_EVEN) return (date_iso_week(d) & 1) == 0;
        return true;
    }
    case RULE_MONTH_DAY: {
        int dim = date_days_in_month(d.year, d.month);
        int target = r->day;
        if (r->clamp_short_month && target > dim) target = dim;
        return d.day == target;
    }
    case RULE_YEAR_DAY: {
        if (d.month != r->month) return false;
        int dim = date_days_in_month(d.year, d.month);
        int target = r->day;
        if (r->clamp_short_month && target > dim) target = dim;
        return d.day == target;
    }
    case RULE_MONTHLY:
    default:
        return false;
    }
}

bool planner_rule_matches_month(const RecurrenceRule *r, int year, int month) {
    if (!r || !r->enabled || r->type != RULE_MONTHLY) return false;
    if (date_is_valid(r->end_date) &&
        month_cmp(year, month, r->end_date.year, r->end_date.month) > 0) {
        return false;
    }
    return true;
}

bool planner_rule_has_end(const RecurrenceRule *r) {
    return r && date_is_valid(r->end_date);
}

void planner_format_rule_end(const RecurrenceRule *r, char *buf, size_t size) {
    if (!buf || size == 0) return;
    buf[0] = '\0';
    if (!planner_rule_has_end(r)) return;
    char iso[16];
    date_to_iso(r->end_date, iso, sizeof(iso));
    snprintf(buf, size, "until %s", iso);
}

void planner_format_rule_badges(const RecurrenceRule *r, char *buf, size_t size) {
    if (!buf || size == 0) return;
    buf[0] = '\0';
    if (!r) return;

    const char *type = "?";
    switch (r->type) {
    case RULE_DAILY:     type = "D";  break;
    case RULE_WEEKDAYS:  type = "W";  break;
    case RULE_MONTH_DAY: type = "MD"; break;
    case RULE_YEAR_DAY:  type = "Y";  break;
    case RULE_MONTHLY:   type = "M";  break;
    default:             type = "?";  break;
    }

    if (r->type == RULE_WEEKDAYS && r->week_parity == WEEK_PARITY_ODD) {
        snprintf(buf, size, "[%s][O]", type);
    } else if (r->type == RULE_WEEKDAYS && r->week_parity == WEEK_PARITY_EVEN) {
        snprintf(buf, size, "[%s][E]", type);
    } else {
        snprintf(buf, size, "[%s]", type);
    }
}

int planner_tag_color_get(const AppState *app, const char *tag) {
    if (!app || !tag || !tag[0] || strcmp(tag, "none") == 0) return 0;
    for (int i = 0; i < app->tag_color_count; i++) {
        if (strcmp(app->tag_colors[i].tag, tag) == 0) return app->tag_colors[i].color;
    }
    return 0;
}

bool planner_tag_color_set(AppState *app, const char *tag, int color) {
    if (!app) return false;
    if (!tag || !tag[0] || strcmp(tag, "none") == 0) return false;
    if (color < 0 || color > 8) return false;

    int found = -1;
    for (int i = 0; i < app->tag_color_count; i++) {
        if (strcmp(app->tag_colors[i].tag, tag) == 0) {
            found = i;
            break;
        }
    }

    if (color == 0) {
        if (found < 0) return false;
        for (int i = found; i < app->tag_color_count - 1; i++) {
            app->tag_colors[i] = app->tag_colors[i + 1];
        }
        app->tag_color_count--;
        return true;
    }

    if (found >= 0) {
        if (app->tag_colors[found].color == color) return false;
        app->tag_colors[found].color = color;
        return true;
    }
    if (app->tag_color_count >= MAX_TAG_COLORS) return false;
    TagColor *tc = &app->tag_colors[app->tag_color_count++];
    snprintf(tc->tag, sizeof(tc->tag), "%s", tag);
    tc->color = color;
    return true;
}

void planner_format_rule_sched(const RecurrenceRule *r, char *buf, size_t size) {
    if (!r || size == 0) return;
    switch (r->type) {
    case RULE_DAILY:
        snprintf(buf, size, "Daily");
        break;
    case RULE_WEEKDAYS: {
        unsigned m = r->weekday_mask & 0x7FU;
        char days[80];
        if (m == 0x7FU) {
            snprintf(days, sizeof(days), "Every day");
        } else if (m == 0x1FU) {
            snprintf(days, sizeof(days), "Mon-Fri");
        } else if (m == 0x60U) {
            snprintf(days, sizeof(days), "Sat-Sun");
        } else {
            size_t pos = 0;
            days[0] = '\0';
            for (int d = 0; d < 7 && pos + 1 < sizeof(days); d++) {
                if (m & (1U << d)) {
                    int wrote = snprintf(days + pos, sizeof(days) - pos, "%s%s",
                                         pos > 0 ? "," : "", date_weekday_short(d));
                    if (wrote < 0) break;
                    pos += (size_t)wrote;
                    if (pos >= sizeof(days)) { pos = sizeof(days) - 1; break; }
                }
            }
            if (!days[0]) snprintf(days, sizeof(days), "No days");
        }
        const char *suffix = "";
        if (r->week_parity == WEEK_PARITY_ODD)       suffix = " (odd weeks)";
        else if (r->week_parity == WEEK_PARITY_EVEN) suffix = " (even weeks)";
        snprintf(buf, size, "%s%s", days, suffix);
        break;
    }
    case RULE_MONTH_DAY:
        snprintf(buf, size, "Day %d/mo%s", r->day, r->clamp_short_month ? "" : "!");
        break;
    case RULE_YEAR_DAY:
        snprintf(buf, size, "%02d %s/yr", r->day, date_month_short(r->month));
        break;
    case RULE_MONTHLY:
        snprintf(buf, size, "Monthly");
        break;
    default:
        snprintf(buf, size, "Custom");
        break;
    }
}

static bool dated_origin_exists(const AppState *app, int rule_id, Date origin) {
    for (int i = 0; i < app->dated_count; i++) {
        const DatedTask *t = &app->dated[i];
        if (t->rule_id == rule_id && date_eq(t->origin_date, origin)) {
            return true;
        }
    }
    return false;
}

static bool dated_uncompleted_rule_exists_up_to(const AppState *app, int rule_id, Date d) {
    for (int i = 0; i < app->dated_count; i++) {
        const DatedTask *t = &app->dated[i];
        if (t->rule_id == rule_id && !t->done && !t->skipped &&
            date_cmp(t->scheduled_date, d) <= 0) {
            return true;
        }
    }
    return false;
}

int planner_materialize_dated_rule(AppState *app, int rule_idx, Date d) {
    if (rule_idx < 0 || rule_idx >= app->rule_count) return -1;
    if (app->dated_count >= MAX_DATED) return -1;

    const RecurrenceRule *r = &app->rules[rule_idx];
    for (int i = 0; i < app->dated_count; i++) {
        if (app->dated[i].rule_id == r->id && date_eq(app->dated[i].origin_date, d)) {
            return i;
        }
    }

    DatedTask *t = &app->dated[app->dated_count];
    memset(t, 0, sizeof(*t));
    t->id             = planner_next_id(app);
    t->rule_id        = r->id;
    t->scheduled_date = d;
    t->origin_date    = d;
    t->done           = false;
    t->pinned         = r->pinned;
    t->is_note        = r->is_note;
    t->carried_over   = false;
    t->skipped        = false;
    if (r->tag[0]) {
        memcpy(t->tag, r->tag, sizeof(t->tag));
        t->tag[sizeof(t->tag) - 1] = '\0';
    } else {
        strcpy(t->tag, "none");
    }
    memcpy(t->text, r->text, sizeof(t->text));
    t->text[sizeof(t->text) - 1] = '\0';
    t->created_at     = time(NULL);
    t->done_at        = 0;
    return app->dated_count++;
}

static bool monthly_origin_exists(const AppState *app, int rule_id, int year, int month) {
    for (int i = 0; i < app->monthly_count; i++) {
        const MonthlyTask *m = &app->monthly[i];
        if (m->rule_id == rule_id && m->origin_year == year && m->origin_month == month) {
            return true;
        }
    }
    return false;
}

static bool monthly_uncompleted_rule_exists(const AppState *app, int rule_id, int year, int month) {
    for (int i = 0; i < app->monthly_count; i++) {
        const MonthlyTask *m = &app->monthly[i];
        if (m->rule_id == rule_id && !m->done && !m->skipped &&
            month_cmp(m->year, m->month, year, month) <= 0) {
            return true;
        }
    }
    return false;
}

int planner_materialize_monthly_rule(AppState *app, int rule_idx, int year, int month) {
    if (rule_idx < 0 || rule_idx >= app->rule_count) return -1;
    if (app->monthly_count >= MAX_MONTHLY) return -1;

    const RecurrenceRule *r = &app->rules[rule_idx];
    for (int i = 0; i < app->monthly_count; i++) {
        if (app->monthly[i].rule_id == r->id &&
            app->monthly[i].origin_year == year &&
            app->monthly[i].origin_month == month) {
            return i;
        }
    }

    MonthlyTask *m = &app->monthly[app->monthly_count];
    memset(m, 0, sizeof(*m));
    m->id           = planner_next_id(app);
    m->rule_id      = r->id;
    m->year         = year;
    m->month        = month;
    m->origin_year  = year;
    m->origin_month = month;
    m->done         = false;
    m->pinned       = r->pinned;
    m->is_note      = r->is_note;
    m->carried_over = false;
    m->skipped      = false;
    if (r->tag[0]) {
        memcpy(m->tag, r->tag, sizeof(m->tag));
        m->tag[sizeof(m->tag) - 1] = '\0';
    } else {
        strcpy(m->tag, "none");
    }
    memcpy(m->text, r->text, sizeof(m->text));
    m->text[sizeof(m->text) - 1] = '\0';
    m->created_at   = time(NULL);
    m->done_at      = 0;
    return app->monthly_count++;
}

/* Purge obsolete skipped tombstones (past dates or disabled/missing rules) */
static bool purge_stale_tombstones(AppState *app, Date today) {
    bool changed = false;

    int wd = 0;
    for (int i = 0; i < app->dated_count; i++) {
        const DatedTask *t = &app->dated[i];
        if (t->skipped) {
            int ri = planner_find_rule_by_id(app, t->rule_id);
            if (ri < 0 || !app->rules[ri].enabled || date_cmp(t->origin_date, today) < 0) {
                changed = true;
                continue;
            }
        }
        app->dated[wd++] = *t;
    }
    app->dated_count = wd;

    int wm = 0;
    for (int i = 0; i < app->monthly_count; i++) {
        const MonthlyTask *m = &app->monthly[i];
        if (m->skipped) {
            int ri = planner_find_rule_by_id(app, m->rule_id);
            if (ri < 0 || !app->rules[ri].enabled ||
                month_cmp(m->origin_year, m->origin_month, today.year, today.month) < 0) {
                changed = true;
                continue;
            }
        }
        app->monthly[wm++] = *m;
    }
    app->monthly_count = wm;

    return changed;
}

void planner_refresh_rule_instances(AppState *app, int rule_id, Date today) {
    int ri = planner_find_rule_by_id(app, rule_id);
    const RecurrenceRule *r = (ri >= 0) ? &app->rules[ri] : NULL;

    /* Reconcile dated[] instances of rule_id */
    int wd = 0;
    for (int i = 0; i < app->dated_count; i++) {
        DatedTask *t = &app->dated[i];
        if (t->rule_id == rule_id) {
            if (!r || !r->enabled) {
                /* Rule paused or deleted: drop pending & skipped instances */
                if (!t->done) continue;
            } else {
                /* Rule enabled/edited: clear skipped tombstones so rule applies cleanly */
                if (t->skipped) continue;
                if (!t->done) {
                    if (r->type == RULE_MONTHLY ||
                        (date_cmp(t->origin_date, today) >= 0 &&
                         !planner_rule_matches_date(r, t->origin_date))) {
                        continue;
                    }
                    t->is_note = r->is_note;
                    t->pinned  = r->pinned;
                    memcpy(t->tag,  r->tag,  sizeof(t->tag));
                    memcpy(t->text, r->text, sizeof(t->text));
                }
            }
        }
        app->dated[wd++] = *t;
    }
    app->dated_count = wd;

    /* Reconcile monthly[] instances of rule_id */
    int wm = 0;
    for (int i = 0; i < app->monthly_count; i++) {
        MonthlyTask *m = &app->monthly[i];
        if (m->rule_id == rule_id) {
            if (!r || !r->enabled) {
                if (!m->done) continue;
            } else {
                if (m->skipped) continue;
                if (!m->done) {
                    if (!planner_rule_matches_month(r, m->year, m->month)) continue;
                    m->is_note = r->is_note;
                    m->pinned  = r->pinned;
                    memcpy(m->tag,  r->tag,  sizeof(m->tag));
                    memcpy(m->text, r->text, sizeof(m->text));
                }
            }
        }
        app->monthly[wm++] = *m;
    }
    app->monthly_count = wm;

    storage_save_dated(app);
    storage_save_monthly(app);

    if (r && r->enabled) {
        planner_sync_to_date(app, today);
    }
}

void planner_sync_to_date(AppState *app, Date today) {
    bool dirty = purge_stale_tombstones(app, today);

    Date start = app->last_sync_date;
    if (!date_is_valid(start) || date_cmp(start, today) > 0) {
        start = today;
        dirty = true;
    } else if (date_days_between(start, today) > 366) {
        start = date_add_days(today, -366);
        dirty = true;
    }

    /* 1. Generate missed recurring tasks on past days [start .. today-1] (skip notes) */
    for (Date d = start; date_cmp(d, today) < 0; d = date_add_days(d, 1)) {
        for (int ri = 0; ri < app->rule_count; ri++) {
            const RecurrenceRule *r = &app->rules[ri];
            if (r->is_note) continue;
            if (!planner_rule_matches_date(r, d)) continue;
            if (dated_origin_exists(app, r->id, d)) continue;
            if (dated_uncompleted_rule_exists_up_to(app, r->id, d)) continue;
            if (planner_materialize_dated_rule(app, ri, d) >= 0) {
                dirty = true;
            }
        }
    }

    /* 2. Carry over all unfinished past dated TASKS (not notes) to `today` */
    for (int i = 0; i < app->dated_count; i++) {
        DatedTask *t = &app->dated[i];
        if (!t->is_note && !t->done && !t->skipped &&
            date_cmp(t->scheduled_date, today) < 0) {
            t->scheduled_date = today;
            t->carried_over   = true;
            dirty = true;
        }
    }

    /* 3. Generate today's recurring tasks & notes */
    for (int ri = 0; ri < app->rule_count; ri++) {
        const RecurrenceRule *r = &app->rules[ri];
        if (!planner_rule_matches_date(r, today)) continue;
        if (dated_origin_exists(app, r->id, today)) continue;
        if (!r->is_note && dated_uncompleted_rule_exists_up_to(app, r->id, today)) continue;
        if (planner_materialize_dated_rule(app, ri, today) >= 0) {
            dirty = true;
        }
    }

    /* 4. Carry over unfinished past monthly TASKS (not notes) to current month */
    for (int i = 0; i < app->monthly_count; i++) {
        MonthlyTask *m = &app->monthly[i];
        if (!m->is_note && !m->done && !m->skipped &&
            month_cmp(m->year, m->month, today.year, today.month) < 0) {
            m->year         = today.year;
            m->month        = today.month;
            m->carried_over = true;
            dirty = true;
        }
    }

    /* 5. Materialize current month's recurring monthly goals & notes */
    for (int ri = 0; ri < app->rule_count; ri++) {
        const RecurrenceRule *r = &app->rules[ri];
        if (!planner_rule_matches_month(r, today.year, today.month)) continue;
        if (monthly_origin_exists(app, r->id, today.year, today.month)) continue;
        if (!r->is_note && monthly_uncompleted_rule_exists(app, r->id, today.year, today.month)) continue;
        if (planner_materialize_monthly_rule(app, ri, today.year, today.month) >= 0) {
            dirty = true;
        }
    }

    if (!date_eq(app->last_sync_date, today)) {
        app->last_sync_date = today;
        dirty = true;
    }

    if (dirty) {
        storage_save_dated(app);
        storage_save_monthly(app);
        storage_save_state(app);
    }
}

void planner_date_counts(const AppState *app, Date d, Date today,
                         int *pend_out, int *done_out, int *overdue_out) {
    int pend = 0, done = 0, overdue = 0;

    for (int i = 0; i < app->dated_count; i++) {
        const DatedTask *t = &app->dated[i];
        if (t->skipped || t->is_note || !date_eq(t->scheduled_date, d)) continue;
        if (t->done) {
            done++;
        } else {
            pend++;
            if (t->carried_over || date_cmp(d, today) < 0) overdue++;
        }
    }

    if (date_cmp(d, today) > 0) {
        for (int ri = 0; ri < app->rule_count; ri++) {
            const RecurrenceRule *r = &app->rules[ri];
            if (r->is_note || !planner_rule_matches_date(r, d)) continue;
            if (dated_origin_exists(app, r->id, d)) continue;
            pend++;
        }
    }

    if (pend_out)    *pend_out = pend;
    if (done_out)    *done_out = done;
    if (overdue_out) *overdue_out = overdue;
}

void planner_month_day_counts(const AppState *app, int year, int month, Date today,
                              int pend[32], int done[32], int ov[32]) {
    memset(pend, 0, sizeof(int) * 32);
    memset(done, 0, sizeof(int) * 32);
    memset(ov,   0, sizeof(int) * 32);

    uint32_t origin_mask[MAX_RULES];
    memset(origin_mask, 0, sizeof(origin_mask));

    for (int i = 0; i < app->dated_count; i++) {
        const DatedTask *t = &app->dated[i];
        if (t->rule_id > 0 &&
            t->origin_date.year == year && t->origin_date.month == month &&
            t->origin_date.day >= 1 && t->origin_date.day <= 31) {
            int ri = planner_find_rule_by_id(app, t->rule_id);
            if (ri >= 0) origin_mask[ri] |= (1U << t->origin_date.day);
        }

        if (t->skipped || t->is_note) continue;
        if (t->scheduled_date.year != year || t->scheduled_date.month != month) continue;
        int d = t->scheduled_date.day;
        if (d < 1 || d > 31) continue;

        if (t->done) {
            done[d]++;
        } else {
            pend[d]++;
            if (t->carried_over || date_cmp(t->scheduled_date, today) < 0) ov[d]++;
        }
    }

    int dim = date_days_in_month(year, month);
    for (int ri = 0; ri < app->rule_count; ri++) {
        const RecurrenceRule *r = &app->rules[ri];
        if (!r->enabled || r->is_note || r->type == RULE_MONTHLY) continue;
        for (int d = 1; d <= dim; d++) {
            Date cell = date_make(year, month, d);
            if (date_cmp(cell, today) <= 0) continue;
            if (origin_mask[ri] & (1U << d)) continue;
            if (planner_rule_matches_date(r, cell)) {
                pend[d]++;
            }
        }
    }
}

int planner_month_goal_count(const AppState *app, int year, int month, Date today) {
    int count = 0;
    for (int i = 0; i < app->monthly_count; i++) {
        const MonthlyTask *m = &app->monthly[i];
        if (!m->skipped && !m->is_note && m->year == year && m->month == month) {
            count++;
        }
    }
    if (month_cmp(year, month, today.year, today.month) > 0) {
        for (int ri = 0; ri < app->rule_count; ri++) {
            const RecurrenceRule *r = &app->rules[ri];
            if (r->is_note || !planner_rule_matches_month(r, year, month)) continue;
            if (monthly_origin_exists(app, r->id, year, month)) continue;
            count++;
        }
    }
    return count;
}

const char *planner_vis_text(const AppState *app, const VisItem *vi) {
    switch (vi->kind) {
    case VIS_GENERAL:         return app->todos[vi->index].text;
    case VIS_DATED:           return app->dated[vi->index].text;
    case VIS_MONTHLY:         return app->monthly[vi->index].text;
    case VIS_VIRTUAL_DATED:
    case VIS_VIRTUAL_MONTHLY:
    case VIS_RULE:            return app->rules[vi->index].text;
    default:                  return "";
    }
}

const char *planner_vis_tag(const AppState *app, const VisItem *vi) {
    switch (vi->kind) {
    case VIS_GENERAL:         return app->todos[vi->index].tag;
    case VIS_DATED:           return app->dated[vi->index].tag;
    case VIS_MONTHLY:         return app->monthly[vi->index].tag;
    case VIS_VIRTUAL_DATED:
    case VIS_VIRTUAL_MONTHLY:
    case VIS_RULE:            return app->rules[vi->index].tag;
    default:                  return "none";
    }
}

bool planner_vis_done(const AppState *app, const VisItem *vi) {
    switch (vi->kind) {
    case VIS_GENERAL:         return app->todos[vi->index].done;
    case VIS_DATED:           return app->dated[vi->index].done;
    case VIS_MONTHLY:         return app->monthly[vi->index].done;
    case VIS_VIRTUAL_DATED:
    case VIS_VIRTUAL_MONTHLY: return false;
    case VIS_RULE:            return !app->rules[vi->index].enabled;
    default:                  return false;
    }
}

bool planner_vis_pinned(const AppState *app, const VisItem *vi) {
    switch (vi->kind) {
    case VIS_GENERAL:         return app->todos[vi->index].pinned;
    case VIS_DATED:           return app->dated[vi->index].pinned;
    case VIS_MONTHLY:         return app->monthly[vi->index].pinned;
    case VIS_VIRTUAL_DATED:
    case VIS_VIRTUAL_MONTHLY:
    case VIS_RULE:            return app->rules[vi->index].pinned;
    default:                  return false;
    }
}

bool planner_vis_overdue(const AppState *app, const VisItem *vi) {
    if (vi->kind == VIS_DATED) {
        const DatedTask *t = &app->dated[vi->index];
        return !t->is_note && !t->done && t->carried_over;
    }
    if (vi->kind == VIS_MONTHLY) {
        const MonthlyTask *m = &app->monthly[vi->index];
        return !m->is_note && !m->done && m->carried_over;
    }
    return false;
}

bool planner_vis_is_note(const AppState *app, const VisItem *vi) {
    switch (vi->kind) {
    case VIS_GENERAL:         return app->todos[vi->index].is_note;
    case VIS_DATED:           return app->dated[vi->index].is_note;
    case VIS_MONTHLY:         return app->monthly[vi->index].is_note;
    case VIS_VIRTUAL_DATED:
    case VIS_VIRTUAL_MONTHLY:
    case VIS_RULE:            return app->rules[vi->index].is_note;
    default:                  return false;
    }
}

static bool item_matches_filters(const AppState *app, const VisItem *vi) {
    if (app->filter_tag[0]) {
        const char *tag = planner_vis_tag(app, vi);
        if (strcmp(tag, app->filter_tag) != 0) return false;
    }
    if (g_search_low[0]) {
        char hlow[MAX_LINE * 2];
        utf8_lowercase(planner_vis_text(app, vi), hlow, sizeof(hlow));
        if (!strstr(hlow, g_search_low)) return false;
    }
    return true;
}

static void push_vis_item(AppState *app, VisKind kind, int index,
                          Date d, bool is_month_extra) {
    if (app->vis_count >= MAX_VIS) return;
    VisItem cand = { kind, index, d, is_month_extra };
    bool is_note = planner_vis_is_note(app, &cand);

    /* Update tag cache across all items in the active view */
    const char *tag = planner_vis_tag(app, &cand);
    if (tag[0] && strcmp(tag, "none") != 0) {
        int found = -1;
        for (int j = 0; j < app->utag_n; j++) {
            if (strcmp(app->utags[j], tag) == 0) { found = j; break; }
        }
        if (found < 0 && app->utag_n < MAX_UTAGS) {
            snprintf(app->utags[app->utag_n], MAX_TAG, "%s", tag);
            app->utag_counts[app->utag_n] = 1;
            app->utag_n++;
        } else if (found >= 0) {
            app->utag_counts[found]++;
        }
    }

    /* Frame stats track actionable tasks (notes never block 100% completion) */
    if (!is_note) {
        if (kind == VIS_RULE) {
            app->stat_total++;
            if (app->rules[index].enabled) app->stat_pend++;
            else                           app->stat_done++;
            if (app->rules[index].pinned)  app->stat_pin++;
        } else {
            app->stat_total++;
            if (planner_vis_done(app, &cand))    app->stat_done++;
            else                                 app->stat_pend++;
            if (planner_vis_pinned(app, &cand))  app->stat_pin++;
            if (planner_vis_overdue(app, &cand)) app->stat_overdue++;
        }
    }

    if (!item_matches_filters(app, &cand)) return;

    /* Respect per-tab note visibility ('z' fold) */
    if (is_note && !app->show_notes[app->view]) {
        app->hidden_note_count++;
        return;
    }

    app->vis[app->vis_count++] = cand;
}

static int vis_item_cmp(const void *a, const void *b) {
    const VisItem *A = (const VisItem *)a;
    const VisItem *B = (const VisItem *)b;
    const AppState *app = g_sort_app;

    bool a_note = planner_vis_is_note(app, A);
    bool b_note = planner_vis_is_note(app, B);

    if (!a_note && !b_note && app->view == VIEW_DAILY) {
        if (A->is_month_extra != B->is_month_extra) {
            return A->is_month_extra ? 1 : -1;
        }
    } else if (app->view == VIEW_DAYS || app->view == VIEW_MONTHLY) {
        int dcmp = date_cmp(A->date, B->date);
        if (dcmp != 0) return dcmp;
    }

    if (a_note != b_note) return a_note ? 1 : -1;

    if (!a_note && app->view != VIEW_RULES) {
        bool a_done = planner_vis_done(app, A);
        bool b_done = planner_vis_done(app, B);
        if (a_done != b_done) return a_done ? 1 : -1;
    }

    bool a_pin = planner_vis_pinned(app, A);
    bool b_pin = planner_vis_pinned(app, B);
    if (a_pin != b_pin) return b_pin ? 1 : -1;

    bool a_ov = planner_vis_overdue(app, A);
    bool b_ov = planner_vis_overdue(app, B);
    if (a_ov != b_ov) return b_ov ? 1 : -1;

    if (A->kind != B->kind) return (int)A->kind - (int)B->kind;
    return A->index - B->index;
}

static void collect_date_items(AppState *app, Date d, Date today) {
    for (int i = 0; i < app->dated_count; i++) {
        const DatedTask *t = &app->dated[i];
        if (t->skipped || !date_eq(t->scheduled_date, d)) continue;
        push_vis_item(app, VIS_DATED, i, d, false);
    }

    if (date_cmp(d, today) > 0) {
        for (int ri = 0; ri < app->rule_count; ri++) {
            const RecurrenceRule *r = &app->rules[ri];
            if (!planner_rule_matches_date(r, d)) continue;
            if (dated_origin_exists(app, r->id, d)) continue;
            push_vis_item(app, VIS_VIRTUAL_DATED, ri, d, false);
        }
    }
}

static void collect_month_goals_for_daily(AppState *app, int year, int month, Date today) {
    Date md = date_make(year, month, 1);
    for (int i = 0; i < app->monthly_count; i++) {
        const MonthlyTask *m = &app->monthly[i];
        if (m->skipped || m->year != year || m->month != month) continue;
        push_vis_item(app, VIS_MONTHLY, i, md, !m->is_note);
    }

    if (month_cmp(year, month, today.year, today.month) > 0) {
        for (int ri = 0; ri < app->rule_count; ri++) {
            const RecurrenceRule *r = &app->rules[ri];
            if (!planner_rule_matches_month(r, year, month)) continue;
            if (monthly_origin_exists(app, r->id, year, month)) continue;
            push_vis_item(app, VIS_VIRTUAL_MONTHLY, ri, md, !r->is_note);
        }
    }
}

static void collect_all_monthly_agenda(AppState *app, Date today) {
    for (int i = 0; i < app->monthly_count; i++) {
        const MonthlyTask *m = &app->monthly[i];
        if (m->skipped) continue;
        if (month_cmp(m->year, m->month, today.year, today.month) < 0) continue;
        push_vis_item(app, VIS_MONTHLY, i, date_make(m->year, m->month, 1), false);
    }

    bool has_mrule = false;
    for (int ri = 0; ri < app->rule_count; ri++) {
        if (planner_rule_matches_month(&app->rules[ri], today.year, today.month)) { has_mrule = true; break; }
    }
    if (!has_mrule) return;

    for (int step = 0; step < 12; step++) {
        Date md = date_add_months(date_make(today.year, today.month, 1), step);
        for (int ri = 0; ri < app->rule_count; ri++) {
            const RecurrenceRule *r = &app->rules[ri];
            if (!planner_rule_matches_month(r, md.year, md.month)) continue;
            if (monthly_origin_exists(app, r->id, md.year, md.month)) continue;
            push_vis_item(app, VIS_VIRTUAL_MONTHLY, ri,
                          date_make(md.year, md.month, 1), false);
        }
    }
}

#define RULE_PREVIEW_HORIZON_DAYS 90

static int rule_preview_horizon_days(RuleType type) {
    switch (type) {
    case RULE_DAILY:
    case RULE_WEEKDAYS:
    case RULE_MONTH_DAY:
    case RULE_YEAR_DAY:
        return RULE_PREVIEW_HORIZON_DAYS;
    default:
        return 0;
    }
}

#define RULE_DATE_HASH_CAP (MAX_DATED * 2)

typedef struct {
    uint64_t key;
    bool     used;
} RuleDateSlot;

static uint64_t rule_date_key(int rule_id, Date d) {
    return ((uint64_t)(uint32_t)rule_id << 32) |
           ((uint64_t)(d.year & 0xFFFF) << 16) |
           ((uint64_t)(d.month & 0xFF) << 8) |
           (uint64_t)(d.day & 0xFF);
}

static unsigned rule_date_hash(uint64_t key) {
    key ^= key >> 33;
    key *= 0xff51afd7ed558ccdULL;
    key ^= key >> 33;
    key *= 0xc4ceb9fe1a85ec53ULL;
    key ^= key >> 33;
    return (unsigned)key;
}

static void rule_date_insert(RuleDateSlot *slots, int rule_id, Date d) {
    uint64_t key = rule_date_key(rule_id, d);
    unsigned mask = RULE_DATE_HASH_CAP - 1;
    unsigned h = rule_date_hash(key) & mask;

    while (slots[h].used) {
        if (slots[h].key == key) return;
        h = (h + 1) & mask;
    }
    slots[h].key  = key;
    slots[h].used = true;
}

static bool rule_date_contains(const RuleDateSlot *slots, int rule_id, Date d) {
    uint64_t key = rule_date_key(rule_id, d);
    unsigned mask = RULE_DATE_HASH_CAP - 1;
    unsigned h = rule_date_hash(key) & mask;

    while (slots[h].used) {
        if (slots[h].key == key) return true;
        h = (h + 1) & mask;
    }
    return false;
}

static void collect_days_agenda(AppState *app, Date today) {
    RuleDateSlot fut_slots[RULE_DATE_HASH_CAP];
    memset(fut_slots, 0, sizeof(fut_slots));

    for (int i = 0; i < app->dated_count; i++) {
        const DatedTask *t = &app->dated[i];
        if (t->rule_id > 0 && date_cmp(t->origin_date, today) > 0) {
            rule_date_insert(fut_slots, t->rule_id, t->origin_date);
        }
        if (t->skipped) continue;
        if (date_cmp(t->scheduled_date, today) < 0) continue;
        push_vis_item(app, VIS_DATED, i, t->scheduled_date, false);
    }

    int max_horizon = 0;
    for (int ri = 0; ri < app->rule_count; ri++) {
        if (!app->rules[ri].enabled) continue;
        int h = rule_preview_horizon_days(app->rules[ri].type);
        if (h > max_horizon) max_horizon = h;
    }
    if (max_horizon == 0) return;

    for (int offset = 1; offset <= max_horizon; offset++) {
        Date d = date_add_days(today, offset);
        for (int ri = 0; ri < app->rule_count; ri++) {
            const RecurrenceRule *r = &app->rules[ri];
            if (!r->enabled) continue;
            if (offset > rule_preview_horizon_days(r->type)) continue;
            if (!planner_rule_matches_date(r, d)) continue;

            if (rule_date_contains(fut_slots, r->id, d)) continue;
            push_vis_item(app, VIS_VIRTUAL_DATED, ri, d, false);
        }
    }
}

TaskSchedMode planner_default_mode_for_view(ViewMode view) {
    switch (view) {
    case VIEW_DAILY:   return SCHED_ONCE_DATE;
    case VIEW_DAYS:    return SCHED_ONCE_DATE;
    case VIEW_MONTHLY: return SCHED_ONCE_MONTH;
    case VIEW_GENERAL: return SCHED_SIMPLE_TODO;
    case VIEW_RULES:   return SCHED_WEEKDAYS;
    default:           return SCHED_SIMPLE_TODO;
    }
}

TaskSchedMode planner_mode_from_rule(RuleType rtype) {
    switch (rtype) {
    case RULE_DAILY:     return SCHED_DAILY;
    case RULE_WEEKDAYS:  return SCHED_WEEKDAYS;
    case RULE_MONTH_DAY: return SCHED_MONTH_DAY;
    case RULE_YEAR_DAY:  return SCHED_YEAR_DAY;
    case RULE_MONTHLY:   return SCHED_MONTHLY_REC;
    default:             return SCHED_DAILY;
    }
}

RuleType planner_rule_from_mode(TaskSchedMode mode) {
    switch (mode) {
    case SCHED_DAILY:       return RULE_DAILY;
    case SCHED_WEEKDAYS:    return RULE_WEEKDAYS;
    case SCHED_MONTH_DAY:   return RULE_MONTH_DAY;
    case SCHED_YEAR_DAY:    return RULE_YEAR_DAY;
    case SCHED_MONTHLY_REC: return RULE_MONTHLY;
    default:                return RULE_DAILY;
    }
}

void planner_rebuild_vis(AppState *app) {
    Date today = date_today();
    app->vis_count         = 0;
    app->hidden_note_count = 0;
    app->utag_n            = 0;
    app->stat_pend         = 0;
    app->stat_done         = 0;
    app->stat_pin          = 0;
    app->stat_overdue      = 0;
    app->stat_total        = 0;

    if (app->search[0]) {
        utf8_lowercase(app->search, g_search_low, sizeof(g_search_low));
    } else {
        g_search_low[0] = '\0';
    }

    switch (app->view) {
    case VIEW_DAILY:
        app->active_date = today;
        collect_date_items(app, today, today);
        collect_month_goals_for_daily(app, today.year, today.month, today);
        break;

    case VIEW_DAYS:
        collect_days_agenda(app, today);
        break;

    case VIEW_MONTHLY:
        collect_all_monthly_agenda(app, today);
        break;

    case VIEW_GENERAL:
        for (int i = 0; i < app->todo_count; i++) {
            push_vis_item(app, VIS_GENERAL, i, today, false);
        }
        break;

    case VIEW_RULES:
        for (int i = 0; i < app->rule_count; i++) {
            push_vis_item(app, VIS_RULE, i, today, false);
        }
        break;

    default:
        break;
    }

    if (app->vis_count > 1) {
        g_sort_app = app;
        qsort(app->vis, (size_t)app->vis_count, sizeof(VisItem), vis_item_cmp);
        g_sort_app = NULL;
    }

    if (app->sel >= app->vis_count) {
        app->sel = (app->vis_count > 0) ? app->vis_count - 1 : 0;
    }
    if (app->sel < 0) app->sel = 0;

    if ((app->view == VIEW_DAYS || app->view == VIEW_MONTHLY) && app->vis_count > 0) {
        app->active_date = app->vis[app->sel].date;
    } else {
        app->active_date = today;
    }

    app->tags_dirty = false;
}

void planner_app_init(AppState *app, const char *custom_data_dir) {
    app->todo_count        = 0;
    app->dated_count       = 0;
    app->monthly_count     = 0;
    app->rule_count        = 0;
    app->next_id           = 1;
    app->last_sync_date    = date_make(0, 0, 0);
    app->view              = VIEW_DAILY;
    app->active_date       = date_today();
    app->sel               = 0;
    app->list_top          = 0;
    app->search[0]         = '\0';
    app->filter_tag[0]     = '\0';
    app->vis_count         = 0;
    app->hidden_note_count = 0;
    app->utag_n            = 0;
    app->tags_dirty        = false;
    app->tag_color_count   = 0;
    app->stat_pend         = 0;
    app->stat_done         = 0;
    app->stat_pin          = 0;
    app->stat_overdue      = 0;
    app->stat_total        = 0;
    app->smsg[0]           = '\0';
    app->smsg_ttl          = 0;
    app->celebrate         = 0;
    app->utf8_ok           = utf8_detect_locale();
    app->running           = true;

    storage_init_paths(&app->paths, custom_data_dir);
    storage_load_all(app);
    planner_sync_to_date(app, app->active_date);
    planner_rebuild_vis(app);
}
