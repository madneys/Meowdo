#include "actions.h"
#include "calendar.h"
#include "date_utils.h"
#include "editor.h"
#include "planner.h"
#include "storage.h"
#include "ui.h"
#include "utf8.h"
#include <ctype.h>
#include <ncurses.h>
#include <stdio.h>
#include <string.h>

static void sync_active_date_from_sel(AppState *app) {
    if ((app->view == VIEW_DAYS || app->view == VIEW_MONTHLY) &&
        app->vis_count > 0 && app->sel >= 0 && app->sel < app->vis_count) {
        app->active_date = app->vis[app->sel].date;
    }
}

static bool materialize_if_virtual(AppState *app, VisItem *vi) {
    int idx;
    if (vi->kind == VIS_VIRTUAL_DATED) {
        idx = planner_materialize_dated_rule(app, vi->index, vi->date);
    } else if (vi->kind == VIS_VIRTUAL_MONTHLY) {
        idx = planner_materialize_monthly_rule(app, vi->index, vi->date.year, vi->date.month);
    } else {
        return true;
    }
    if (idx < 0) {
        planner_set_msg(app, "storage full!");
        return false;
    }
    vi->kind = vi->kind == VIS_VIRTUAL_DATED ? VIS_DATED : VIS_MONTHLY;
    vi->index = idx;
    storage_save_state(app);
    return true;
}

static bool is_recurring_sched_mode(TaskSchedMode mode) {
    return mode == SCHED_DAILY ||
           mode == SCHED_WEEKDAYS ||
           mode == SCHED_MONTH_DAY ||
           mode == SCHED_YEAR_DAY ||
           mode == SCHED_MONTHLY_REC;
}

static void normalize_tag(const char *raw, char *clean, size_t size) {
    size_t ci = 0;
    for (const char *p = raw ? raw : ""; *p && ci + 1 < size; p++) {
        if (*p == '#' && ci == 0) continue;
        if (!isspace((unsigned char)*p) && *p != '|') {
            clean[ci++] = (char)tolower((unsigned char)*p);
        }
    }
    clean[ci] = '\0';
}

static void form_effective_tag(const TaskForm *form, char *out, size_t size) {
    char clean[MAX_TAG];
    normalize_tag(form ? form->tag : "", clean, sizeof(clean));
    snprintf(out, size, "%s", clean[0] ? clean : "none");
}

static void apply_form_tag_color(AppState *app, const TaskForm *form,
                                 const char *final_tag) {
    if (!form || (!form->tag_color_touched && form->tag_color == 0)) return;
    if (!final_tag || !final_tag[0] || strcmp(final_tag, "none") == 0) return;
    if (planner_tag_color_set(app, final_tag, form->tag_color)) {
        storage_save_tags(app);
    }
}

void action_move_up(AppState *app) {
    if (app->sel > 0) app->sel--;
    sync_active_date_from_sel(app);
}

void action_move_down(AppState *app) {
    if (app->sel < app->vis_count - 1) app->sel++;
    sync_active_date_from_sel(app);
}

void action_jump_top(AppState *app) {
    app->sel = 0;
    sync_active_date_from_sel(app);
}

void action_jump_bottom(AppState *app) {
    app->sel = (app->vis_count > 0) ? app->vis_count - 1 : 0;
    sync_active_date_from_sel(app);
}

void action_page_up(AppState *app, int step) {
    if (step < 1) step = 1;
    app->sel -= step;
    if (app->sel < 0) app->sel = 0;
    sync_active_date_from_sel(app);
}

void action_page_down(AppState *app, int step) {
    if (step < 1) step = 1;
    app->sel += step;
    if (app->sel >= app->vis_count) {
        app->sel = (app->vis_count > 0) ? app->vis_count - 1 : 0;
    }
    sync_active_date_from_sel(app);
}

void action_switch_view(AppState *app, ViewMode target) {
    if (target < 0 || target >= VIEW_COUNT) return;
    app->filter_tag[0] = '\0';
    app->view          = target;
    app->sel           = 0;
    app->list_top      = 0;
    planner_rebuild_vis(app);

    static const char *msgs[VIEW_COUNT] = {
        "view: 1:Daily",
        "view: 2:Days",
        "view: 3:Month",
        "view: 4:Todos",
        "view: 5:Rules"
    };
    planner_set_msg(app, msgs[target]);
}

void action_cycle_view(AppState *app, int delta) {
    int next = ((int)app->view + delta + VIEW_COUNT) % VIEW_COUNT;
    action_switch_view(app, (ViewMode)next);
}

void action_open_calendar(AppState *app) {
    calendar_open_popup(app);
}

void action_toggle_notes(AppState *app) {
    app->show_notes[app->view] = !app->show_notes[app->view];
    planner_rebuild_vis(app);
    planner_set_msg(app, app->show_notes[app->view]
                         ? "notes shown on this tab!"
                         : "notes hidden on this tab (z:show)~");
}

void action_toggle_expand_notes(AppState *app) {
    if (!app->show_notes[app->view]) {
        app->show_notes[app->view]   = true;
        app->expand_notes[app->view] = true;
        planner_rebuild_vis(app);
        planner_set_msg(app, "notes shown & expanded!");
        return;
    }
    app->expand_notes[app->view] = !app->expand_notes[app->view];
    planner_rebuild_vis(app);
    planner_set_msg(app, app->expand_notes[app->view]
                         ? "notes expanded (full text)!"
                         : "notes collapsed to 1 line~");
}

/* Check before deleting the original. A converted preview needs a skip
 * marker, while removing a rule frees its pending instances. */
static bool form_fits(const AppState *app, TaskSchedMode mode, const VisItem *original) {
    if (mode == SCHED_SIMPLE_TODO) return app->todo_count < MAX_TODOS;
    if (is_recurring_sched_mode(mode)) return app->rule_count < MAX_RULES;

    int rule_id = original && original->kind == VIS_RULE ? app->rules[original->index].id : 0;
    if (mode == SCHED_ONCE_DATE) {
        int extra = original && original->kind == VIS_VIRTUAL_DATED;
        if (app->dated_count + extra < MAX_DATED) return true;
        if (rule_id > 0) {
            for (int i = 0; i < app->dated_count; i++) {
                if (app->dated[i].rule_id == rule_id && !app->dated[i].done) return true;
            }
        }
    } else if (mode == SCHED_ONCE_MONTH) {
        int extra = original && original->kind == VIS_VIRTUAL_MONTHLY;
        if (app->monthly_count + extra < MAX_MONTHLY) return true;
        if (rule_id > 0) {
            for (int i = 0; i < app->monthly_count; i++) {
                if (app->monthly[i].rule_id == rule_id && !app->monthly[i].done) return true;
            }
        }
    }
    return false;
}

bool actions_insert_form(AppState *app, const TaskForm *form,
                         const char *tag, bool pinned) {
    (void)tag;
    if (!form_fits(app, form->mode, NULL)) return false;
    char final_tag_buf[MAX_TAG];
    form_effective_tag(form, final_tag_buf, sizeof(final_tag_buf));
    const char *final_tag = final_tag_buf;
    apply_form_tag_color(app, form, final_tag);

    if (form->mode == SCHED_SIMPLE_TODO) {
        Todo *t = &app->todos[app->todo_count++];
        memset(t, 0, offsetof(Todo, text));
        t->pinned     = pinned;
        t->is_note    = form->is_note;
        snprintf(t->tag,  sizeof(t->tag),  "%s", final_tag);
        snprintf(t->text, sizeof(t->text), "%s", form->text);
        t->created_at = time(NULL);
        storage_save_todos(app);
        return true;
    }

    if (form->mode == SCHED_ONCE_DATE) {
        DatedTask *t = &app->dated[app->dated_count++];
        memset(t, 0, offsetof(DatedTask, text));
        t->id             = planner_next_id(app);
        t->rule_id        = 0;
        t->scheduled_date = form->target_date;
        t->origin_date    = form->target_date;
        t->pinned         = pinned;
        t->is_note        = form->is_note;
        snprintf(t->tag,  sizeof(t->tag),  "%s", final_tag);
        snprintf(t->text, sizeof(t->text), "%s", form->text);
        t->created_at     = time(NULL);
        storage_save_dated(app);
        storage_save_state(app);
        return true;
    }

    if (form->mode == SCHED_ONCE_MONTH) {
        MonthlyTask *m = &app->monthly[app->monthly_count++];
        memset(m, 0, offsetof(MonthlyTask, text));
        m->id           = planner_next_id(app);
        m->rule_id      = 0;
        m->year         = form->target_date.year;
        m->month        = form->target_date.month;
        m->origin_year  = form->target_date.year;
        m->origin_month = form->target_date.month;
        m->pinned       = pinned;
        m->is_note      = form->is_note;
        snprintf(m->tag,  sizeof(m->tag),  "%s", final_tag);
        snprintf(m->text, sizeof(m->text), "%s", form->text);
        m->created_at   = time(NULL);
        storage_save_monthly(app);
        storage_save_state(app);
        return true;
    }

    if (is_recurring_sched_mode(form->mode)) {
        RecurrenceRule *r = &app->rules[app->rule_count++];
        memset(r, 0, offsetof(RecurrenceRule, text));
        r->id                = planner_next_id(app);
        r->enabled           = true;
        r->pinned            = pinned;
        r->is_note           = form->is_note;
        r->type              = planner_rule_from_mode(form->mode);
        r->weekday_mask      = form->weekday_mask & 0x7FU;
        r->week_parity       = form->week_parity;
        if (r->week_parity < WEEK_PARITY_ANY || r->week_parity > WEEK_PARITY_EVEN) {
            r->week_parity = WEEK_PARITY_ANY;
        }
        r->month             = form->month;
        r->day               = form->day;
        r->clamp_short_month = form->clamp_short_month;
        r->end_date          = date_is_valid(form->end_date) ? form->end_date
                                                              : date_make(0, 0, 0);
        snprintf(r->tag,  sizeof(r->tag),  "%s", final_tag);
        snprintf(r->text, sizeof(r->text), "%s", form->text);
        r->created_at        = time(NULL);
        storage_save_rules(app);
        storage_save_state(app);
        planner_refresh_rule_instances(app, r->id, date_today());
        return true;
    }
    return false;
}

void action_create_item(AppState *app) {
    Date base_date = date_today();
    if ((app->view == VIEW_DAYS || app->view == VIEW_MONTHLY) &&
        app->vis_count > 0 && app->sel >= 0 && app->sel < app->vis_count) {
        base_date = app->vis[app->sel].date;
    }

    TaskForm form;
    memset(&form, 0, sizeof(form));
    form.is_note           = false;
    form.mode              = planner_default_mode_for_view(app->view);
    form.target_date       = base_date;
    form.weekday_mask      = (1U << date_weekday(base_date));
    form.month             = base_date.month;
    form.day               = base_date.day;
    form.clamp_short_month = true;
    snprintf(form.tag, sizeof(form.tag), "%s",
             app->filter_tag[0] ? app->filter_tag : "none");
    form.tag_color = planner_tag_color_get(app, form.tag);

    if (!popup_edit_task_form("New Task / Note", &form, app)) {
        return;
    }

    if (actions_insert_form(app, &form, NULL, false)) {
        planner_rebuild_vis(app);
        if (form.is_note && !app->show_notes[app->view]) {
            planner_set_msg(app, "note saved (press z to show notes)~");
        } else {
            planner_set_msg(app, form.is_note ? "note added! nya~" : "task added! nya~");
        }
    } else {
        planner_set_msg(app, "storage full!");
    }
}

static bool delete_vis_item_quiet(AppState *app, VisItem vi) {
    if (!materialize_if_virtual(app, &vi)) return false;
    switch (vi.kind) {
    case VIS_GENERAL:
        for (int i = vi.index; i < app->todo_count - 1; i++) {
            app->todos[i] = app->todos[i + 1];
        }
        app->todo_count--;
        storage_save_todos(app);
        break;
    case VIS_DATED:
        if (app->dated[vi.index].rule_id > 0) {
            app->dated[vi.index].skipped = true;
        } else {
            for (int i = vi.index; i < app->dated_count - 1; i++) {
                app->dated[i] = app->dated[i + 1];
            }
            app->dated_count--;
        }
        storage_save_dated(app);
        break;
    case VIS_MONTHLY:
        if (app->monthly[vi.index].rule_id > 0) {
            app->monthly[vi.index].skipped = true;
        } else {
            for (int i = vi.index; i < app->monthly_count - 1; i++) {
                app->monthly[i] = app->monthly[i + 1];
            }
            app->monthly_count--;
        }
        storage_save_monthly(app);
        break;
    case VIS_RULE: {
        int del_rule_id = app->rules[vi.index].id;
        for (int i = vi.index; i < app->rule_count - 1; i++) {
            app->rules[i] = app->rules[i + 1];
        }
        app->rule_count--;
        storage_save_rules(app);
        planner_refresh_rule_instances(app, del_rule_id, date_today());
        break;
    }
    default:
        return false;
    }
    return true;
}

static int resolve_parent_rule_idx(const AppState *app, VisItem vi) {
    if (vi.kind == VIS_RULE || vi.kind == VIS_VIRTUAL_DATED || vi.kind == VIS_VIRTUAL_MONTHLY) {
        return vi.index;
    }
    if (vi.kind == VIS_DATED && app->dated[vi.index].rule_id > 0) {
        return planner_find_rule_by_id(app, app->dated[vi.index].rule_id);
    }
    if (vi.kind == VIS_MONTHLY && app->monthly[vi.index].rule_id > 0) {
        return planner_find_rule_by_id(app, app->monthly[vi.index].rule_id);
    }
    return -1;
}

static void meta_add(char *buf, size_t size, const char *s) {
    if (!buf || size < 2 || !s || !s[0]) return;
    size_t used = strlen(buf);
    if (used > 0) {
        if (used + 4 >= size) return;
        memcpy(buf + used, "   ", 3);
        used += 3;
        buf[used] = '\0';
    }
    snprintf(buf + used, size - used, "%s", s);
}

static void build_read_meta(const AppState *app, const VisItem *vi,
                            char *buf, size_t size) {
    buf[0] = '\0';
    char tmp[160];

    const char *tag = planner_vis_tag(app, vi);
    if (tag && tag[0] && strcmp(tag, "none") != 0) {
        snprintf(tmp, sizeof(tmp), "#%s", tag);
        meta_add(buf, size, tmp);
    }

    int parent_ri = resolve_parent_rule_idx(app, *vi);
    if (vi->kind == VIS_RULE) {
        char sched[64];
        planner_format_rule_sched(&app->rules[vi->index], sched, sizeof(sched));
        meta_add(buf, size, sched);
        char endbuf[32];
        planner_format_rule_end(&app->rules[vi->index], endbuf, sizeof(endbuf));
        if (endbuf[0]) meta_add(buf, size, endbuf);
        meta_add(buf, size, app->rules[vi->index].enabled ? "rule ON" : "rule paused");
    } else if (parent_ri >= 0) {
        char sched[64];
        planner_format_rule_sched(&app->rules[parent_ri], sched, sizeof(sched));
        meta_add(buf, size, sched);
        char endbuf[32];
        planner_format_rule_end(&app->rules[parent_ri], endbuf, sizeof(endbuf));
        if (endbuf[0]) meta_add(buf, size, endbuf);
    }

    char datebuf[48];
    if (vi->kind == VIS_DATED || vi->kind == VIS_VIRTUAL_DATED) {
        if (date_is_valid(vi->date)) {
            date_format_pretty(vi->date, datebuf, sizeof(datebuf));
            meta_add(buf, size, datebuf);
        }
        if (vi->kind == VIS_DATED && app->dated[vi->index].carried_over) {
            date_format_pretty(app->dated[vi->index].origin_date, datebuf, sizeof(datebuf));
            snprintf(tmp, sizeof(tmp), "carried from %s", datebuf);
            meta_add(buf, size, tmp);
        }
    } else if (vi->kind == VIS_MONTHLY || vi->kind == VIS_VIRTUAL_MONTHLY) {
        if (date_is_valid(vi->date)) {
            snprintf(datebuf, sizeof(datebuf), "%s %04d",
                     date_month_name(vi->date.month), vi->date.year);
            meta_add(buf, size, datebuf);
        }
    } else if (vi->kind == VIS_GENERAL) {
        meta_add(buf, size, "undated");
    }

    if (vi->kind != VIS_RULE && !planner_vis_is_note(app, vi)) {
        if (planner_vis_done(app, vi)) {
            meta_add(buf, size, "done");
        } else if (planner_vis_overdue(app, vi)) {
            meta_add(buf, size, "overdue");
        } else {
            meta_add(buf, size, "pending");
        }
    }
    if (planner_vis_pinned(app, vi)) meta_add(buf, size, "pinned");
}

void action_read_selected(AppState *app) {
    if (app->vis_count <= 0 || app->sel < 0 || app->sel >= app->vis_count) return;

    const VisItem *vi = &app->vis[app->sel];
    bool is_note = planner_vis_is_note(app, vi);

    char title[48];
    snprintf(title, sizeof(title), " =^..^=  %s ", is_note ? "Note" : "Task");

    char meta[512];
    build_read_meta(app, vi, meta, sizeof(meta));

    popup_show_reader(title, meta, planner_vis_text(app, vi));
}

void action_edit_selected(AppState *app) {
    if (app->vis_count <= 0) return;
    VisItem orig_vi = app->vis[app->sel];

    TaskForm form;
    memset(&form, 0, sizeof(form));
    snprintf(form.text, sizeof(form.text), "%s", planner_vis_text(app, &orig_vi));
    form.is_note           = planner_vis_is_note(app, &orig_vi);
    form.target_date       = date_is_valid(orig_vi.date) ? orig_vi.date : date_today();
    form.weekday_mask      = (1U << date_weekday(form.target_date));
    form.month             = form.target_date.month;
    form.day               = form.target_date.day;
    form.clamp_short_month = true;
    snprintf(form.tag, sizeof(form.tag), "%s", planner_vis_tag(app, &orig_vi));
    form.tag_color = planner_tag_color_get(app, form.tag);

    int parent_ri = resolve_parent_rule_idx(app, orig_vi);
    if (parent_ri >= 0) {
        const RecurrenceRule *r = &app->rules[parent_ri];
        form.is_note           = r->is_note;
        form.mode              = planner_mode_from_rule(r->type);
        form.weekday_mask      = r->weekday_mask;
        form.week_parity       = r->week_parity;
        form.month             = r->month;
        form.day               = r->day;
        form.clamp_short_month = r->clamp_short_month;
        form.end_date          = r->end_date;
    } else if (orig_vi.kind == VIS_GENERAL) {
        form.mode = SCHED_SIMPLE_TODO;
    } else if (orig_vi.kind == VIS_DATED) {
        form.mode = SCHED_ONCE_DATE;
    } else if (orig_vi.kind == VIS_MONTHLY) {
        form.mode = SCHED_ONCE_MONTH;
    }

    if (!popup_edit_task_form("Edit Task / Note", &form, app)) {
        return;
    }

    char final_tag[MAX_TAG];
    form_effective_tag(&form, final_tag, sizeof(final_tag));

    /* If editing a recurring rule (directly or via its instance) and keeping it recurring */
    if (parent_ri >= 0 && is_recurring_sched_mode(form.mode)) {
        RecurrenceRule *r = &app->rules[parent_ri];
        r->is_note           = form.is_note;
        r->type              = planner_rule_from_mode(form.mode);
        r->weekday_mask      = form.weekday_mask & 0x7FU;
        r->week_parity       = form.week_parity;
        if (r->week_parity < WEEK_PARITY_ANY || r->week_parity > WEEK_PARITY_EVEN) {
            r->week_parity = WEEK_PARITY_ANY;
        }
        r->month             = form.month;
        r->day               = form.day;
        r->clamp_short_month = form.clamp_short_month;
        r->end_date          = date_is_valid(form.end_date) ? form.end_date
                                                              : date_make(0, 0, 0);
        snprintf(r->tag, MAX_TAG, "%s", final_tag);
        snprintf(r->text, MAX_LINE, "%s", form.text);
        storage_save_rules(app);
        planner_refresh_rule_instances(app, r->id, date_today());
    } else if (parent_ri < 0 && orig_vi.kind == VIS_GENERAL && form.mode == SCHED_SIMPLE_TODO) {
        app->todos[orig_vi.index].is_note = form.is_note;
        snprintf(app->todos[orig_vi.index].tag, MAX_TAG, "%s", final_tag);
        snprintf(app->todos[orig_vi.index].text, MAX_LINE, "%s", form.text);
        storage_save_todos(app);
    } else if (parent_ri < 0 && orig_vi.kind == VIS_DATED && form.mode == SCHED_ONCE_DATE) {
        DatedTask *t = &app->dated[orig_vi.index];
        t->is_note = form.is_note;
        snprintf(t->tag, MAX_TAG, "%s", final_tag);
        snprintf(t->text, MAX_LINE, "%s", form.text);
        if (!date_eq(t->scheduled_date, form.target_date)) {
            t->scheduled_date = form.target_date;
            if (date_cmp(form.target_date, date_today()) >= 0) {
                t->carried_over = false;
            }
        }
        storage_save_dated(app);
    } else if (parent_ri < 0 && orig_vi.kind == VIS_MONTHLY && form.mode == SCHED_ONCE_MONTH) {
        MonthlyTask *m = &app->monthly[orig_vi.index];
        m->is_note = form.is_note;
        snprintf(m->tag, MAX_TAG, "%s", final_tag);
        snprintf(m->text, MAX_LINE, "%s", form.text);
        m->year  = form.target_date.year;
        m->month = form.target_date.month;
        storage_save_monthly(app);
    } else {
        bool saved_pin = planner_vis_pinned(app, &orig_vi);
        if (!form_fits(app, form.mode, &orig_vi)) {
            planner_set_msg(app, "storage full!");
            return;
        }
        if (!delete_vis_item_quiet(app, orig_vi)) return;
        if (!actions_insert_form(app, &form, NULL, saved_pin)) {
            planner_set_msg(app, "storage full!");
            planner_rebuild_vis(app);
            return;
        }
    }

    apply_form_tag_color(app, &form, final_tag);
    planner_rebuild_vis(app);
    planner_set_msg(app, "updated! nya~");
}

static void check_celebrate(AppState *app) {
    if (app->view != VIEW_DAILY) return;

    Date today = date_today();
    int total = 0, pending = 0;
    for (int i = 0; i < app->dated_count; i++) {
        const DatedTask *t = &app->dated[i];
        if (t->is_note || t->skipped || !date_eq(t->scheduled_date, today)) continue;
        total++;
        if (!t->done) pending++;
    }

    if (total > 0 && pending == 0) {
        app->celebrate = 10;
        planner_set_msg(app, "DAILY DONE!! purrfect!! =^..^=");
    }
}

void action_toggle_done(AppState *app) {
    if (app->vis_count <= 0) return;
    VisItem orig = app->vis[app->sel];

    if (orig.kind == VIS_RULE) {
        RecurrenceRule *r = &app->rules[orig.index];
        r->enabled = !r->enabled;
        storage_save_rules(app);
        planner_refresh_rule_instances(app, r->id, date_today());
        planner_rebuild_vis(app);
        planner_set_msg(app, r->enabled ? "rule enabled & synced!" : "rule paused~");
        return;
    }

    if (planner_vis_is_note(app, &orig)) {
        planner_set_msg(app, "it's a note! (e:edit, z:hide)~");
        return;
    }

    VisItem vi = orig;
    if (!materialize_if_virtual(app, &vi)) return;
    bool now_done = false;

    switch (vi.kind) {
    case VIS_GENERAL: {
        Todo *t = &app->todos[vi.index];
        t->done = !t->done;
        t->done_at = t->done ? time(NULL) : 0;
        now_done = t->done;
        storage_save_todos(app);
        break;
    }
    case VIS_DATED: {
        DatedTask *t = &app->dated[vi.index];
        t->done = !t->done;
        t->done_at = t->done ? time(NULL) : 0;
        now_done = t->done;
        storage_save_dated(app);
        break;
    }
    case VIS_MONTHLY: {
        MonthlyTask *m = &app->monthly[vi.index];
        m->done = !m->done;
        m->done_at = m->done ? time(NULL) : 0;
        now_done = m->done;
        storage_save_monthly(app);
        break;
    }
    default:
        return;
    }

    planner_rebuild_vis(app);
    if (now_done) {
        bool in_advance = (vi.kind == VIS_DATED && date_cmp(vi.date, date_today()) > 0);
        planner_set_msg(app, in_advance ? "completed in advance! :3" : "done! good job :3");
        if (!vi.is_month_extra) check_celebrate(app);
    } else {
        planner_set_msg(app, "back to pending~");
    }
}

void action_toggle_pin(AppState *app) {
    if (app->vis_count <= 0) return;
    VisItem vi = app->vis[app->sel];
    if (!materialize_if_virtual(app, &vi)) return;
    bool pinned = false;

    switch (vi.kind) {
    case VIS_GENERAL:
        app->todos[vi.index].pinned = !app->todos[vi.index].pinned;
        pinned = app->todos[vi.index].pinned;
        storage_save_todos(app);
        break;
    case VIS_DATED:
        app->dated[vi.index].pinned = !app->dated[vi.index].pinned;
        pinned = app->dated[vi.index].pinned;
        storage_save_dated(app);
        break;
    case VIS_MONTHLY:
        app->monthly[vi.index].pinned = !app->monthly[vi.index].pinned;
        pinned = app->monthly[vi.index].pinned;
        storage_save_monthly(app);
        break;
    case VIS_RULE:
        app->rules[vi.index].pinned = !app->rules[vi.index].pinned;
        pinned = app->rules[vi.index].pinned;
        storage_save_rules(app);
        break;
    default:
        return;
    }

    planner_rebuild_vis(app);
    planner_set_msg(app, pinned ? "pinned! *" : "unpinned~");
}

void action_set_tag(AppState *app) {
    if (app->vis_count <= 0) return;
    VisItem vi = app->vis[app->sel];

    char hint[256] = "enter tag (empty = clear)";
    if (app->utag_n > 0) {
        int hpos = snprintf(hint, sizeof(hint), "existing: ");
        for (int i = 0; i < app->utag_n && i < 6 && hpos < (int)sizeof(hint) - 4; i++) {
            hpos += snprintf(hint + hpos, sizeof(hint) - (size_t)hpos, "#%s ", app->utags[i]);
        }
    }

    char buf[MAX_TAG] = "";
    const char *cur_tag = planner_vis_tag(app, &vi);
    if (cur_tag[0] && strcmp(cur_tag, "none") != 0) {
        snprintf(buf, sizeof(buf), "%s", cur_tag);
    }

    if (!popup_edit_text("Set tag", hint, buf, sizeof(buf), true)) {
        return;
    }

    if (!materialize_if_virtual(app, &vi)) return;
    char clean[MAX_TAG];
    normalize_tag(buf, clean, sizeof(clean));
    const char *final_tag = clean[0] ? clean : "none";

    switch (vi.kind) {
    case VIS_GENERAL:
        snprintf(app->todos[vi.index].tag, MAX_TAG, "%s", final_tag);
        storage_save_todos(app);
        break;
    case VIS_DATED:
        snprintf(app->dated[vi.index].tag, MAX_TAG, "%s", final_tag);
        storage_save_dated(app);
        break;
    case VIS_MONTHLY:
        snprintf(app->monthly[vi.index].tag, MAX_TAG, "%s", final_tag);
        storage_save_monthly(app);
        break;
    case VIS_RULE:
        snprintf(app->rules[vi.index].tag, MAX_TAG, "%s", final_tag);
        storage_save_rules(app);
        break;
    default:
        return;
    }

    planner_rebuild_vis(app);
    planner_set_msg(app, clean[0] ? "tag set!" : "tag cleared~");
}

void action_delete_selected(AppState *app) {
    if (app->vis_count <= 0) return;
    VisItem vi = app->vis[app->sel];

    char preview[80];
    utf8_trunc_to_width(planner_vis_text(app, &vi), preview, sizeof(preview), 40);
    char prompt[112];
    snprintf(prompt, sizeof(prompt), "Delete \"%s\"?", preview);
    if (!popup_confirm(prompt, "", true)) return;

    if (!delete_vis_item_quiet(app, vi)) return;
    planner_rebuild_vis(app);
    planner_set_msg(app, "deleted! poof~");
}

void action_delete_all_in_view(AppState *app) {
    if (app->vis_count <= 0) return;

    char prompt[80];
    snprintf(prompt, sizeof(prompt), "Delete all %d items in current view?", app->vis_count);
    if (!popup_confirm(prompt, "!! THIS CANNOT BE UNDONE !!", false)) return;

    if (app->view == VIEW_GENERAL) {
        bool kill[MAX_TODOS] = { false };
        for (int k = 0; k < app->vis_count; k++) {
            if (app->vis[k].kind == VIS_GENERAL) kill[app->vis[k].index] = true;
        }
        int w = 0;
        for (int i = 0; i < app->todo_count; i++) {
            if (!kill[i]) app->todos[w++] = app->todos[i];
        }
        app->todo_count = w;
        storage_save_todos(app);
    } else if (app->view == VIEW_RULES) {
        bool kill[MAX_RULES] = { false };
        int killed_ids[MAX_RULES];
        int kn = 0;
        for (int k = 0; k < app->vis_count; k++) {
            if (app->vis[k].kind == VIS_RULE) {
                kill[app->vis[k].index] = true;
                killed_ids[kn++] = app->rules[app->vis[k].index].id;
            }
        }
        int w = 0;
        for (int i = 0; i < app->rule_count; i++) {
            if (!kill[i]) app->rules[w++] = app->rules[i];
        }
        app->rule_count = w;
        storage_save_rules(app);
        Date today = date_today();
        for (int k = 0; k < kn; k++) {
            planner_refresh_rule_instances(app, killed_ids[k], today);
        }
    } else {
        /* Only touch ALREADY materialized items; never poison future virtual dates! */
        for (int k = app->vis_count - 1; k >= 0; k--) {
            VisItem vi = app->vis[k];
            if (vi.kind == VIS_DATED) {
                app->dated[vi.index].skipped = true;
            } else if (vi.kind == VIS_MONTHLY) {
                app->monthly[vi.index].skipped = true;
            }
        }
        int wd = 0;
        for (int i = 0; i < app->dated_count; i++) {
            if (app->dated[i].skipped && app->dated[i].rule_id == 0) continue;
            app->dated[wd++] = app->dated[i];
        }
        app->dated_count = wd;

        int wm = 0;
        for (int i = 0; i < app->monthly_count; i++) {
            if (app->monthly[i].skipped && app->monthly[i].rule_id == 0) continue;
            app->monthly[wm++] = app->monthly[i];
        }
        app->monthly_count = wm;

        storage_save_dated(app);
        storage_save_monthly(app);
    }

    app->sel      = 0;
    app->list_top = 0;
    planner_rebuild_vis(app);
    planner_set_msg(app, "clean slate! fresh start nya~");
}

void action_search(AppState *app) {
    char buf[MAX_LINE];
    snprintf(buf, sizeof(buf), "%s", app->search);

    const char *title = (app->view == VIEW_DAYS) ? "Jump to Date or Search" : "Search";
    const char *hint  = (app->view == VIEW_DAYS)
                        ? "date (28, 25.12, 2026-12-25) or text filter (empty=clear)"
                        : "type to filter (empty = clear)";

    if (!popup_edit_text(title, hint, buf, sizeof(buf), true)) {
        return;
    }

    /* In 2:Days, if input parses as a valid date, jump directly to that date! */
    if (app->view == VIEW_DAYS && buf[0]) {
        Date target;
        if (date_parse_flexible(buf, date_today(), true, &target)) {
            app->search[0] = '\0';
            planner_rebuild_vis(app);
            int best = 0;
            for (int i = 0; i < app->vis_count; i++) {
                best = i;
                if (date_cmp(app->vis[i].date, target) >= 0) break;
            }
            app->sel         = best;
            app->list_top    = 0;
            app->active_date = target;

            char pretty[40], msg[64];
            date_format_pretty(target, pretty, sizeof(pretty));
            snprintf(msg, sizeof(msg), "jumped to %s", pretty);
            planner_set_msg(app, msg);
            return;
        }
    }

    snprintf(app->search, sizeof(app->search), "%s", buf);
    app->sel      = 0;
    app->list_top = 0;
    planner_rebuild_vis(app);
}

void action_clear_filters(AppState *app) {
    app->search[0]     = '\0';
    app->filter_tag[0] = '\0';
    app->sel           = 0;
    app->list_top      = 0;
    planner_rebuild_vis(app);
    planner_set_msg(app, "filters cleared~");
}

void action_filter_tag_index(AppState *app, int tag_idx) {
    if (tag_idx < 0) {
        app->filter_tag[0] = '\0';
        app->sel           = 0;
        app->list_top      = 0;
        planner_rebuild_vis(app);
        planner_set_msg(app, "showing all tags");
        return;
    }
    if (tag_idx < app->utag_n) {
        snprintf(app->filter_tag, sizeof(app->filter_tag), "%s", app->utags[tag_idx]);
        app->sel      = 0;
        app->list_top = 0;
        planner_rebuild_vis(app);
        char m[64];
        snprintf(m, sizeof(m), "filter: #%s", app->filter_tag);
        planner_set_msg(app, m);
    }
}

void actions_dispatch_key(AppState *app, int key, int list_area) {
    switch (key) {
    case 'q':        app->running = false;                      break;
    case '?':        popup_show_help();                         break;

    case KEY_UP:
    case 'k':        action_move_up(app);                       break;
    case KEY_DOWN:
    case 'j':        action_move_down(app);                     break;
    case 'g':
    case KEY_HOME:   action_jump_top(app);                      break;
    case 'G':
    case KEY_END:    action_jump_bottom(app);                   break;
    case KEY_PPAGE:  action_page_up(app, list_area / 2);        break;
    case KEY_NPAGE:  action_page_down(app, list_area / 2);      break;

    case 'h':
    case KEY_LEFT:
    case KEY_BTAB:   action_cycle_view(app, -1);                break;
    case 'l':
    case KEY_RIGHT:
    case '\t':       action_cycle_view(app, 1);                 break;
    case KEY_F(1):   action_switch_view(app, VIEW_DAILY);       break;
    case KEY_F(2):   action_switch_view(app, VIEW_DAYS);        break;
    case KEY_F(3):   action_switch_view(app, VIEW_MONTHLY);     break;
    case KEY_F(4):   action_switch_view(app, VIEW_GENERAL);     break;
    case KEY_F(5):   action_switch_view(app, VIEW_RULES);       break;

    case 'c':        action_open_calendar(app);                 break;
    case 'z':        action_toggle_notes(app);                  break;
    case 'Z':        action_toggle_expand_notes(app);           break;
    case 'n':        action_create_item(app);                   break;
    case 'e':        action_edit_selected(app);                 break;
    case ' ':        action_toggle_done(app);                   break;
    case '\n':
    case '\r':
    case KEY_ENTER:  action_read_selected(app);                 break;
    case 'p':        action_toggle_pin(app);                    break;
    case 't':        action_set_tag(app);                       break;
    case 'd':        action_delete_selected(app);               break;
    case 'D':        action_delete_all_in_view(app);            break;

    case '/':        action_search(app);                        break;
    case 27:         action_clear_filters(app);                 break;
    case '0':        action_filter_tag_index(app, -1);          break;
    case '1': case '2': case '3':
    case '4': case '5': case '6':
        action_filter_tag_index(app, key - '1');
        break;

    case KEY_BRACKET_PASTE_START: {
        char sink[256];
        ui_read_bracketed_paste(stdscr, sink, sizeof(sink));
        break;
    }
    case KEY_RESIZE:
    default:
        break;
    }
}

void actions_run_loop(AppState *app) {
    int rows = 0, cols = 0;
    getmaxyx(stdscr, rows, cols);
    Layout layout = ui_detect_layout(rows, cols);

    UiWindows win = { NULL, NULL, NULL, NULL, NULL };
    if (layout != LAYOUT_TOOSMALL) {
        ui_alloc_windows(&win, rows, cols, layout);
    }
    ui_set_context(&win, app);

    while (app->running) {
        Date today = date_today();
        if (!date_eq(today, app->last_sync_date)) {
            planner_sync_to_date(app, today);
            planner_rebuild_vis(app);
            planner_set_msg(app, "new day! tasks synced nya~");
        }

        int nr = 0, nc = 0;
        getmaxyx(stdscr, nr, nc);
        Layout new_layout = ui_detect_layout(nr, nc);
        if (nr != rows || nc != cols || new_layout != layout) {
            rows   = nr;
            cols   = nc;
            layout = new_layout;
            ui_free_windows(&win);
            werase(stdscr);
            wrefresh(stdscr);
            if (layout != LAYOUT_TOOSMALL) {
                ui_alloc_windows(&win, rows, cols, layout);
            }
        }

        if (layout == LAYOUT_TOOSMALL || !win.top) {
            if (layout == LAYOUT_TOOSMALL) {
                ui_draw_toosmall(rows, cols);
            } else {
                erase();
                mvaddstr(0, 0, "Out of memory. Resize or quit with q.");
                refresh();
            }
            timeout(200);
            int key = getch();
            if (key == 'q' || key == 3) app->running = false;
            continue;
        }

        if (app->tags_dirty) {
            planner_rebuild_vis(app);
        }

        ui_render_frame(&win, app, rows, cols, layout);

        timeout(app->celebrate > 0 ? 150 : 30000);
        int key = getch();
        if (app->celebrate > 0) {
            if (key == ERR) {
                app->celebrate--;
            } else if (key == 'q' || key == 3) {
                app->running = false;
            } else if (key == '\n' || key == '\r' || key == KEY_ENTER) {
                app->celebrate = 0;
            }
            continue;
        }
        if (key == ERR) continue;
        if (key == 3) {
            app->running = false;
            break;
        }

        if (app->smsg_ttl > 0) app->smsg_ttl--;
        if (app->smsg_ttl == 0) app->smsg[0] = '\0';

        int area = (rows - 2) - LIST_Y0 - 1;
        if (area < 1) area = 1;
        actions_dispatch_key(app, key, area);
    }

    ui_set_context(NULL, NULL);
    ui_free_windows(&win);
}
