#ifndef MEOWDO_PLANNER_H
#define MEOWDO_PLANNER_H

#include "types.h"

/* Initialize AppState, load files, run daily sync, and build initial view */
void planner_app_init(AppState *app, const char *custom_data_dir);

/* Allocate next unique ID */
int  planner_next_id(AppState *app);

/* Find rule index by its persistent ID (-1 if not found) */
int  planner_find_rule_by_id(const AppState *app, int rule_id);

/* Post a short transient message to the status bar */
void planner_set_msg(AppState *app, const char *msg);

/* Check whether a recurring rule fires on date d / in year-month */
bool planner_rule_matches_date(const RecurrenceRule *r, Date d);
bool planner_rule_matches_month(const RecurrenceRule *r, int year, int month);
bool planner_rule_has_end(const RecurrenceRule *r);

/* Human-readable schedule description (e.g. "Mon,Wed,Fri", "Day 15/mo") */
void planner_format_rule_sched(const RecurrenceRule *r, char *buf, size_t size);
void planner_format_rule_badges(const RecurrenceRule *r, char *buf, size_t size);
void planner_format_rule_end(const RecurrenceRule *r, char *buf, size_t size);

/* Global custom tag colors (0 = no explicit color, use automatic hash) */
int  planner_tag_color_get(const AppState *app, const char *tag);
bool planner_tag_color_set(AppState *app, const char *tag, int color);

/* Daily task generation + overdue carryover up to `today` */
void planner_sync_to_date(AppState *app, Date today);

/* Reconcile materialized instances & clear stale skipped tombstones when a rule
 * is enabled, paused, edited, or deleted. */
void planner_refresh_rule_instances(AppState *app, int rule_id, Date today);

/* Count non-note tasks on a specific calendar date (for calendar badges) */
void planner_date_counts(const AppState *app, Date d, Date today,
                         int *pend_out, int *done_out, int *overdue_out);

/* Compute task counts for all days 1..31 of (year, month) in a single O(N) pass */
void planner_month_day_counts(const AppState *app, int year, int month, Date today,
                              int pend[32], int done[32], int ov[32]);

/* Count month-wide tasks for (year, month) */
int  planner_month_goal_count(const AppState *app, int year, int month, Date today);

/* Materialize a virtual future recurring item into dated[] or monthly[] */
int  planner_materialize_dated_rule(AppState *app, int rule_idx, Date d);
int  planner_materialize_monthly_rule(AppState *app, int rule_idx, int year, int month);

/* Inspect attributes of any VisItem uniformly */
const char *planner_vis_text(const AppState *app, const VisItem *vi);
const char *planner_vis_tag(const AppState *app, const VisItem *vi);
bool        planner_vis_done(const AppState *app, const VisItem *vi);
bool        planner_vis_pinned(const AppState *app, const VisItem *vi);
bool        planner_vis_overdue(const AppState *app, const VisItem *vi);
bool        planner_vis_is_note(const AppState *app, const VisItem *vi);

/* Predefined default schedule mode for creating an item in the given tab */
TaskSchedMode planner_default_mode_for_view(ViewMode view);
TaskSchedMode planner_mode_from_rule(RuleType rtype);
RuleType      planner_rule_from_mode(TaskSchedMode mode);

/* Rebuild visible filtered/sorted list, stats, and tag cache for active view */
void planner_rebuild_vis(AppState *app);

#endif /* MEOWDO_PLANNER_H */
