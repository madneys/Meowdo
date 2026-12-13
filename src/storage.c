#include "storage.h"
#include "date_utils.h"
#include "utf8.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static void strip_newline(char *s) {
    size_t len = strlen(s);
    while (len > 0 && (s[len - 1] == '\n' || s[len - 1] == '\r')) {
        s[--len] = '\0';
    }
}

static int split_pipe_fields(char *line, char **fields, int max_fields) {
    int count = 0;
    char *cur = line;
    while (count < max_fields) {
        fields[count++] = cur;
        char *sep = strchr(cur, '|');
        if (!sep) break;
        *sep = '\0';
        cur = sep + 1;
    }
    return count;
}

/* Open a temporary sibling file for atomic crash-safe saving */
static FILE *open_atomic_tmp(const char *path, char *tmp_out, size_t tmp_sz) {
    int n = snprintf(tmp_out, tmp_sz, "%s.tmp", path);
    if (n < 0 || (size_t)n >= tmp_sz) return NULL;
    return fopen(tmp_out, "w");
}

static void commit_atomic_tmp(FILE *f, const char *tmp_path, const char *dest_path) {
    bool ok = (fflush(f) == 0 && !ferror(f));
    if (fclose(f) != 0) ok = false;
    if (ok) {
        if (rename(tmp_path, dest_path) != 0) {
            remove(tmp_path);
        }
    } else {
        remove(tmp_path);
    }
}

static void prepare_safe_tag_text(const char *tag, char *stag, size_t stag_sz,
                                  const char *txt, char *stxt, size_t stxt_sz) {
    snprintf(stag, stag_sz, "%s", (tag && tag[0]) ? tag : "none");
    utf8_sanitize_pipes(stag);
    if (!stag[0]) snprintf(stag, stag_sz, "none");

    utf8_escape_field(txt ? txt : "", stxt, stxt_sz);
}

void storage_init_paths(AppPaths *paths, const char *custom_dir) {
    memset(paths, 0, sizeof(*paths));

    if (custom_dir && custom_dir[0]) {
        snprintf(paths->base_dir, sizeof(paths->base_dir), "%s", custom_dir);
    } else {
        const char *xdg  = getenv("XDG_DATA_HOME");
        const char *home = getenv("HOME");
        if (xdg && xdg[0]) {
            snprintf(paths->base_dir, sizeof(paths->base_dir), "%s/meowdo", xdg);
        } else if (home && home[0]) {
            snprintf(paths->base_dir, sizeof(paths->base_dir), "%s/.local/share/meowdo", home);
        } else {
            snprintf(paths->base_dir, sizeof(paths->base_dir), ".");
        }
    }

    if (mkdir(paths->base_dir, 0755) != 0 && errno != EEXIST) {
        snprintf(paths->base_dir, sizeof(paths->base_dir), ".");
    }

    snprintf(paths->todos_file,   sizeof(paths->todos_file),   "%.480s/todos.txt",   paths->base_dir);
    snprintf(paths->dated_file,   sizeof(paths->dated_file),   "%.480s/dated.txt",   paths->base_dir);
    snprintf(paths->monthly_file, sizeof(paths->monthly_file), "%.480s/monthly.txt", paths->base_dir);
    snprintf(paths->rules_file,   sizeof(paths->rules_file),   "%.480s/rules.txt",   paths->base_dir);
    snprintf(paths->state_file,   sizeof(paths->state_file),   "%.480s/state.txt",   paths->base_dir);
    snprintf(paths->tags_file,    sizeof(paths->tags_file),    "%.480s/tags.txt",    paths->base_dir);
}

void storage_load_state(AppState *app) {
    app->next_id = 1;
    app->last_sync_date = date_make(0, 0, 0);

    /* Default per-tab note visibility & multi-line expansion:
     * Daily, Todos, Rules -> visible & collapsed by default;
     * Days, Month -> hidden & compact by default */
    app->show_notes[VIEW_DAILY]     = true;
    app->show_notes[VIEW_DAYS]      = false;
    app->show_notes[VIEW_MONTHLY]   = false;
    app->show_notes[VIEW_GENERAL]   = true;
    app->show_notes[VIEW_RULES]     = true;

    app->expand_notes[VIEW_DAILY]   = false;
    app->expand_notes[VIEW_DAYS]    = false;
    app->expand_notes[VIEW_MONTHLY] = false;
    app->expand_notes[VIEW_GENERAL] = false;
    app->expand_notes[VIEW_RULES]   = false;

    FILE *f = fopen(app->paths.state_file, "r");
    if (!f) return;

    char line[256];
    while (fgets(line, (int)sizeof(line), f)) {
        strip_newline(line);
        if (strncmp(line, "next_id=", 8) == 0) {
            long id = strtol(line + 8, NULL, 10);
            if (id > app->next_id && id < 1000000000L) app->next_id = (int)id;
        } else if (strncmp(line, "last_sync=", 10) == 0) {
            Date d;
            if (date_from_iso(line + 10, &d)) {
                app->last_sync_date = d;
            }
        }
    }
    fclose(f);
}

void storage_save_state(const AppState *app) {
    char tmp[MAX_PATH_LEN + 8];
    FILE *f = open_atomic_tmp(app->paths.state_file, tmp, sizeof(tmp));
    if (!f) return;

    char dbuf[32] = "0000-00-00";
    if (date_is_valid(app->last_sync_date)) {
        date_to_iso(app->last_sync_date, dbuf, sizeof(dbuf));
    }
    fprintf(f, "next_id=%d\n", app->next_id);
    fprintf(f, "last_sync=%s\n", dbuf);
    commit_atomic_tmp(f, tmp, app->paths.state_file);
}

void storage_load_todos(AppState *app) {
    app->todo_count = 0;
    FILE *f = fopen(app->paths.todos_file, "r");
    if (!f) return;

    char line[MAX_LINE * 2 + MAX_TAG + 128];
    while (app->todo_count < MAX_TODOS && fgets(line, (int)sizeof(line), f)) {
        strip_newline(line);
        if (strlen(line) < 5) continue;

        char *fields[10];
        int n = split_pipe_fields(line, fields, 10);
        if (n < 4) continue;

        Todo *t = &app->todos[app->todo_count];
        memset(t, 0, offsetof(Todo, text));
        t->pinned     = (fields[0][0] == 'P');
        t->done       = (fields[1][0] == 'x');
        snprintf(t->tag, sizeof(t->tag), "%s", fields[2][0] ? fields[2] : "none");
        utf8_unescape_field(fields[3], t->text, sizeof(t->text));
        t->created_at = (n >= 5) ? (time_t)atol(fields[4]) : time(NULL);
        t->done_at    = (n >= 6) ? (time_t)atol(fields[5]) : 0;
        t->is_note    = (n >= 7 && fields[6][0] == '1');
        app->todo_count++;
    }
    fclose(f);
}

void storage_save_todos(const AppState *app) {
    char tmp[MAX_PATH_LEN + 8];
    FILE *f = open_atomic_tmp(app->paths.todos_file, tmp, sizeof(tmp));
    if (!f) return;

    for (int i = 0; i < app->todo_count; i++) {
        const Todo *t = &app->todos[i];
        char safe_tag[MAX_TAG], safe_text[MAX_LINE * 2 + 2];
        prepare_safe_tag_text(t->tag, safe_tag, sizeof(safe_tag),
                              t->text, safe_text, sizeof(safe_text));

        fprintf(f, "%c|%c|%s|%s|%ld|%ld|%d\n",
                t->pinned ? 'P' : '-',
                t->done   ? 'x' : ' ',
                safe_tag,
                safe_text,
                (long)t->created_at,
                (long)t->done_at,
                t->is_note ? 1 : 0);
    }
    commit_atomic_tmp(f, tmp, app->paths.todos_file);
}

void storage_load_dated(AppState *app) {
    app->dated_count = 0;
    FILE *f = fopen(app->paths.dated_file, "r");
    if (!f) return;

    char line[MAX_LINE * 2 + MAX_TAG + 160];
    while (app->dated_count < MAX_DATED && fgets(line, (int)sizeof(line), f)) {
        strip_newline(line);
        if (!line[0]) continue;

        char *fields[16];
        int n = split_pipe_fields(line, fields, 16);
        if (n < 12) continue;

        Date sched, orig;
        if (!date_from_iso(fields[2], &sched)) continue;
        if (!date_from_iso(fields[3], &orig)) orig = sched;

        DatedTask *t = &app->dated[app->dated_count];
        memset(t, 0, offsetof(DatedTask, text));
        t->id             = atoi(fields[0]);
        t->rule_id        = atoi(fields[1]);
        t->scheduled_date = sched;
        t->origin_date    = orig;
        t->done           = (fields[4][0] == 'x');
        t->pinned         = (fields[5][0] == 'P');
        t->carried_over   = (fields[6][0] == '1');
        t->skipped        = (fields[7][0] == '1');
        snprintf(t->tag, sizeof(t->tag), "%s", fields[8][0] ? fields[8] : "none");
        utf8_unescape_field(fields[9], t->text, sizeof(t->text));
        t->created_at     = (time_t)atol(fields[10]);
        t->done_at        = (time_t)atol(fields[11]);
        t->is_note        = (n >= 13 && fields[12][0] == '1');

        if (t->id >= app->next_id && t->id < 1000000000) app->next_id = t->id + 1;
        app->dated_count++;
    }
    fclose(f);
}

void storage_save_dated(const AppState *app) {
    char tmp[MAX_PATH_LEN + 8];
    FILE *f = open_atomic_tmp(app->paths.dated_file, tmp, sizeof(tmp));
    if (!f) return;

    for (int i = 0; i < app->dated_count; i++) {
        const DatedTask *t = &app->dated[i];
        char sbuf[16], obuf[16], safe_tag[MAX_TAG], safe_text[MAX_LINE * 2 + 2];
        date_to_iso(t->scheduled_date, sbuf, sizeof(sbuf));
        date_to_iso(t->origin_date,    obuf, sizeof(obuf));
        prepare_safe_tag_text(t->tag, safe_tag, sizeof(safe_tag),
                              t->text, safe_text, sizeof(safe_text));

        fprintf(f, "%d|%d|%s|%s|%c|%c|%d|%d|%s|%s|%ld|%ld|%d\n",
                t->id,
                t->rule_id,
                sbuf,
                obuf,
                t->done   ? 'x' : ' ',
                t->pinned ? 'P' : '-',
                t->carried_over ? 1 : 0,
                t->skipped      ? 1 : 0,
                safe_tag,
                safe_text,
                (long)t->created_at,
                (long)t->done_at,
                t->is_note ? 1 : 0);
    }
    commit_atomic_tmp(f, tmp, app->paths.dated_file);
}

void storage_load_monthly(AppState *app) {
    app->monthly_count = 0;
    FILE *f = fopen(app->paths.monthly_file, "r");
    if (!f) return;

    char line[MAX_LINE * 2 + MAX_TAG + 160];
    while (app->monthly_count < MAX_MONTHLY && fgets(line, (int)sizeof(line), f)) {
        strip_newline(line);
        if (!line[0]) continue;

        char *fields[18];
        int n = split_pipe_fields(line, fields, 18);
        if (n < 14) continue;

        int yr = atoi(fields[2]), mo = atoi(fields[3]);
        int oyr = atoi(fields[4]), omo = atoi(fields[5]);
        if (yr < 1970 || yr > 9999 || mo < 1 || mo > 12) continue;
        if (oyr < 1970 || oyr > 9999 || omo < 1 || omo > 12) { oyr = yr; omo = mo; }

        MonthlyTask *t = &app->monthly[app->monthly_count];
        memset(t, 0, offsetof(MonthlyTask, text));
        t->id           = atoi(fields[0]);
        t->rule_id      = atoi(fields[1]);
        t->year         = yr;
        t->month        = mo;
        t->origin_year  = oyr;
        t->origin_month = omo;
        t->done         = (fields[6][0] == 'x');
        t->pinned       = (fields[7][0] == 'P');
        t->carried_over = (fields[8][0] == '1');
        t->skipped      = (fields[9][0] == '1');
        snprintf(t->tag, sizeof(t->tag), "%s", fields[10][0] ? fields[10] : "none");
        utf8_unescape_field(fields[11], t->text, sizeof(t->text));
        t->created_at   = (time_t)atol(fields[12]);
        t->done_at      = (time_t)atol(fields[13]);
        t->is_note      = (n >= 15 && fields[14][0] == '1');

        if (t->id >= app->next_id && t->id < 1000000000) app->next_id = t->id + 1;
        app->monthly_count++;
    }
    fclose(f);
}

void storage_save_monthly(const AppState *app) {
    char tmp[MAX_PATH_LEN + 8];
    FILE *f = open_atomic_tmp(app->paths.monthly_file, tmp, sizeof(tmp));
    if (!f) return;

    for (int i = 0; i < app->monthly_count; i++) {
        const MonthlyTask *t = &app->monthly[i];
        char safe_tag[MAX_TAG], safe_text[MAX_LINE * 2 + 2];
        prepare_safe_tag_text(t->tag, safe_tag, sizeof(safe_tag),
                              t->text, safe_text, sizeof(safe_text));

        fprintf(f, "%d|%d|%d|%d|%d|%d|%c|%c|%d|%d|%s|%s|%ld|%ld|%d\n",
                t->id,
                t->rule_id,
                t->year,
                t->month,
                t->origin_year,
                t->origin_month,
                t->done   ? 'x' : ' ',
                t->pinned ? 'P' : '-',
                t->carried_over ? 1 : 0,
                t->skipped      ? 1 : 0,
                safe_tag,
                safe_text,
                (long)t->created_at,
                (long)t->done_at,
                t->is_note ? 1 : 0);
    }
    commit_atomic_tmp(f, tmp, app->paths.monthly_file);
}

void storage_load_rules(AppState *app) {
    app->rule_count = 0;
    FILE *f = fopen(app->paths.rules_file, "r");
    if (!f) return;

    char line[MAX_LINE * 2 + MAX_TAG + 160];
    while (app->rule_count < MAX_RULES && fgets(line, (int)sizeof(line), f)) {
        strip_newline(line);
        if (!line[0]) continue;

        char *fields[16];
        int n = split_pipe_fields(line, fields, 16);
        if (n < 11) continue;

        RecurrenceRule *r = &app->rules[app->rule_count];
        memset(r, 0, offsetof(RecurrenceRule, text));
        r->id                = atoi(fields[0]);
        r->enabled           = (fields[1][0] != '0');
        r->pinned            = (fields[2][0] == 'P');
        int rtype            = atoi(fields[3]);
        if (rtype < 0 || rtype >= RULE_TYPE_COUNT) rtype = RULE_DAILY;
        r->type              = (RuleType)rtype;
        r->weekday_mask      = (unsigned int)strtoul(fields[4], NULL, 10) & 0x7FU;
        int parity           = (n >= 13) ? atoi(fields[12]) : WEEK_PARITY_ANY;
        if (parity < WEEK_PARITY_ANY || parity > WEEK_PARITY_EVEN) parity = WEEK_PARITY_ANY;
        r->week_parity       = (WeekParity)parity;
        r->month             = atoi(fields[5]);
        if (r->month < 1 || r->month > 12) r->month = 1;
        r->day               = atoi(fields[6]);
        if (r->day < 1 || r->day > 31) r->day = 1;
        r->clamp_short_month = (fields[7][0] != '0');
        snprintf(r->tag, sizeof(r->tag), "%s", fields[8][0] ? fields[8] : "none");
        utf8_unescape_field(fields[9], r->text, sizeof(r->text));
        r->created_at        = (time_t)atol(fields[10]);
        r->is_note           = (n >= 12 && fields[11][0] == '1');
        if (n >= 14 && fields[13][0]) {
            Date end;
            if (date_from_iso(fields[13], &end)) r->end_date = end;
        }

        if (r->id >= app->next_id && r->id < 1000000000) app->next_id = r->id + 1;
        app->rule_count++;
    }
    fclose(f);
}

void storage_save_rules(const AppState *app) {
    char tmp[MAX_PATH_LEN + 8];
    FILE *f = open_atomic_tmp(app->paths.rules_file, tmp, sizeof(tmp));
    if (!f) return;

    for (int i = 0; i < app->rule_count; i++) {
        const RecurrenceRule *r = &app->rules[i];
        char safe_tag[MAX_TAG], safe_text[MAX_LINE * 2 + 2];
        prepare_safe_tag_text(r->tag, safe_tag, sizeof(safe_tag),
                              r->text, safe_text, sizeof(safe_text));
        char endbuf[16] = "";
        if (date_is_valid(r->end_date)) {
            date_to_iso(r->end_date, endbuf, sizeof(endbuf));
        }

        int parity = (int)r->week_parity;
        if (parity < WEEK_PARITY_ANY || parity > WEEK_PARITY_EVEN) parity = WEEK_PARITY_ANY;
        fprintf(f, "%d|%d|%c|%d|%u|%d|%d|%d|%s|%s|%ld|%d|%d|%s\n",
                r->id,
                r->enabled ? 1 : 0,
                r->pinned  ? 'P' : '-',
                (int)r->type,
                r->weekday_mask & 0x7FU,
                r->month,
                r->day,
                r->clamp_short_month ? 1 : 0,
                safe_tag,
                safe_text,
                (long)r->created_at,
                r->is_note ? 1 : 0,
                parity,
                endbuf);
    }
    commit_atomic_tmp(f, tmp, app->paths.rules_file);
}

void storage_load_tags(AppState *app) {
    app->tag_color_count = 0;
    FILE *f = fopen(app->paths.tags_file, "r");
    if (!f) return;

    char line[MAX_TAG * 2 + 32];
    while (app->tag_color_count < MAX_TAG_COLORS && fgets(line, (int)sizeof(line), f)) {
        strip_newline(line);
        if (!line[0]) continue;

        char *fields[4];
        int n = split_pipe_fields(line, fields, 4);
        if (n < 2) continue;

        char tag[MAX_TAG];
        snprintf(tag, sizeof(tag), "%s", fields[0]);
        utf8_sanitize_pipes(tag);
        int color = atoi(fields[1]);
        if (!tag[0] || strcmp(tag, "none") == 0 || color < 1 || color > 8) continue;

        bool duplicate = false;
        for (int i = 0; i < app->tag_color_count; i++) {
            if (strcmp(app->tag_colors[i].tag, tag) == 0) {
                duplicate = true;
                break;
            }
        }
        if (duplicate) continue;

        TagColor *tc = &app->tag_colors[app->tag_color_count++];
        snprintf(tc->tag, sizeof(tc->tag), "%s", tag);
        tc->color = color;
    }
    fclose(f);
}

void storage_save_tags(const AppState *app) {
    char tmp[MAX_PATH_LEN + 8];
    FILE *f = open_atomic_tmp(app->paths.tags_file, tmp, sizeof(tmp));
    if (!f) return;

    for (int i = 0; i < app->tag_color_count; i++) {
        const TagColor *tc = &app->tag_colors[i];
        if (!tc->tag[0] || strcmp(tc->tag, "none") == 0) continue;
        if (tc->color < 1 || tc->color > 8) continue;

        char safe_tag[MAX_TAG];
        snprintf(safe_tag, sizeof(safe_tag), "%s", tc->tag);
        utf8_sanitize_pipes(safe_tag);
        if (!safe_tag[0]) continue;
        fprintf(f, "%s|%d\n", safe_tag, tc->color);
    }
    commit_atomic_tmp(f, tmp, app->paths.tags_file);
}

void storage_load_all(AppState *app) {
    storage_load_state(app);
    storage_load_todos(app);
    storage_load_dated(app);
    storage_load_monthly(app);
    storage_load_rules(app);
    storage_load_tags(app);
}

void storage_save_all(const AppState *app) {
    storage_save_state(app);
    storage_save_todos(app);
    storage_save_dated(app);
    storage_save_monthly(app);
    storage_save_rules(app);
    storage_save_tags(app);
}
