#ifndef MEOWDO_TYPES_H
#define MEOWDO_TYPES_H

#ifndef _XOPEN_SOURCE
#define _XOPEN_SOURCE 700
#endif
#ifndef _XOPEN_SOURCE_EXTENDED
#define _XOPEN_SOURCE_EXTENDED 1
#endif

#include <stdbool.h>
#include <stddef.h>
#include <time.h>

/* ------ capacity constants ------ */
#define MAX_TODOS    1024
#define MAX_DATED    2048
#define MAX_MONTHLY   512
#define MAX_RULES     256
#define MAX_VIS      4096
#define MAX_LINE     8192
#define MAX_TAG        32
#define MAX_UTAGS      64
#define MAX_TAG_COLORS 64
#define MAX_PATH_LEN  512

/* ------ layout constants ------ */
#define LIST_Y0          5
#define BC_H            10
#define MIN_COLS_FULL   84
#define MIN_COLS_COMPACT 28
#define MIN_ROWS        10

typedef enum {
    LAYOUT_FULL = 0,
    LAYOUT_COMPACT,
    LAYOUT_TOOSMALL
} Layout;

/* ------ colour pairs ------ */
enum {
    C_BORDER = 1,
    C_TOPBAR = 2,
    C_SEL    = 3,
    C_DONE   = 4,
    C_PEND   = 5,
    C_BONGO  = 6,
    C_SBAR   = 7,
    C_HDR    = 8,
    C_GREEN  = 9,
    C_PIN    = 10,
    C_TAG1   = 11,
    C_TAG2   = 12,
    C_TAG3   = 13,
    C_TAG4   = 14,
    C_SEARCH = 15,
    C_OVERDUE= 16,
    C_TITLE  = 17,
    C_TAB_ACT= 18,
    C_TAB_IN = 19,
    C_TAG5   = 20,
    C_TAG6   = 21,
    C_TAG7   = 22,
    C_TAG8   = 23,
    C_CELEB2 = 24
};

/* ------ calendar date ------ */
typedef struct {
    int year;   /* e.g. 2026 */
    int month;  /* 1..12 */
    int day;    /* 1..31 */
} Date;

/* ------ active view tabs (Days on 2nd place!) ------ */
typedef enum {
    VIEW_DAILY   = 0,  /* 1:Daily - Today's tasks, monthly goals, notes */
    VIEW_DAYS    = 1,  /* 2:Days  - Scrollable day-by-day tasks agenda */
    VIEW_MONTHLY = 2,  /* 3:Month - Monthly goals grouped by month */
    VIEW_GENERAL = 3,  /* 4:Todos - Classic undated todo list */
    VIEW_RULES   = 4,  /* 5:Rules - Recurring planner rules */
    VIEW_COUNT   = 5
} ViewMode;

/* ------ recurrence rule types ------ */
typedef enum {
    RULE_DAILY     = 0,  /* Every day */
    RULE_WEEKDAYS  = 1,  /* Specific days of week (bitmask Mon=bit0 .. Sun=bit6) */
    RULE_MONTH_DAY = 2,  /* Specific day of month (1..31) */
    RULE_YEAR_DAY  = 3,  /* Specific day of year (month 1..12, day 1..31) */
    RULE_MONTHLY   = 4,  /* Monthly recurring goal (once per month) */
    RULE_TYPE_COUNT = 5
} RuleType;

/* ------ unified task/repeat mode for create & edit dialog ------ */
typedef enum {
    SCHED_SIMPLE_TODO = 0, /* Simple undated item (4:Todos) */
    SCHED_ONCE_DATE   = 1, /* One-time item on a specific date (1:Daily, 2:Days) */
    SCHED_ONCE_MONTH  = 2, /* One-time item for a specific month (3:Month) */
    SCHED_DAILY       = 3, /* Recurring: Every Day */
    SCHED_WEEKDAYS    = 4, /* Recurring: Days of Week */
    SCHED_MONTH_DAY   = 5, /* Recurring: Day of Month */
    SCHED_YEAR_DAY    = 6, /* Recurring: Day of Year */
    SCHED_MONTHLY_REC = 7, /* Recurring: Every Month */
    SCHED_MODE_COUNT  = 8
} TaskSchedMode;

/* ------ even/odd week parity for Days of Week rules ------ */
typedef enum {
    WEEK_PARITY_ANY  = 0,  /* every week (default) */
    WEEK_PARITY_ODD  = 1,  /* odd ISO weeks only */
    WEEK_PARITY_EVEN = 2   /* even ISO weeks only */
} WeekParity;

typedef struct {
    char          text[MAX_LINE];
    bool          is_note;           /* false = Task, true = Note */
    TaskSchedMode mode;
    Date          target_date;       /* date for SCHED_ONCE_DATE, (year,month) for SCHED_ONCE_MONTH */
    unsigned int  weekday_mask;      /* bit 0 = Mon .. bit 6 = Sun */
    WeekParity    week_parity;       /* any / odd / even ISO week for SCHED_WEEKDAYS */
    int           month;             /* 1..12 for SCHED_YEAR_DAY */
    int           day;               /* 1..31 for SCHED_MONTH_DAY / SCHED_YEAR_DAY */
    bool          clamp_short_month;
    char          tag[MAX_TAG];
    int           tag_color;         /* 0 = none/auto, 1..8 = explicit palette */
    bool          tag_color_touched;
    Date          end_date;          /* recurring rules; invalid = no end */
} TaskForm;

/* Keep text last in each record. Initializing only the header and the actual
 * string lets unused pages of the calloc'd text buffers stay untouched. */

/* ------ classic undated todo / note ------ */
typedef struct {
    bool   done;
    bool   pinned;
    bool   is_note;
    char   tag[MAX_TAG];
    time_t created_at;
    time_t done_at;
    char   text[MAX_LINE];
} Todo;

/* ------ dated task / note (specific calendar day) ------ */
typedef struct {
    int    id;
    int    rule_id;         /* 0 = manual, >0 = generated from RecurrenceRule */
    Date   scheduled_date;  /* date on which this item currently sits */
    Date   origin_date;     /* original date it was scheduled/generated for */
    bool   done;
    bool   pinned;
    bool   is_note;
    bool   carried_over;    /* true if unfinished task on past day & moved forward */
    bool   skipped;         /* tombstone if user deleted a single generated instance */
    char   tag[MAX_TAG];
    time_t created_at;
    time_t done_at;
    char   text[MAX_LINE];
} DatedTask;

/* ------ monthly task / note (bound to year + month) ------ */
typedef struct {
    int    id;
    int    rule_id;         /* 0 = manual, >0 = from RULE_MONTHLY */
    int    year;
    int    month;
    int    origin_year;
    int    origin_month;
    bool   done;
    bool   pinned;
    bool   is_note;
    bool   carried_over;
    bool   skipped;
    char   tag[MAX_TAG];
    time_t created_at;
    time_t done_at;
    char   text[MAX_LINE];
} MonthlyTask;

/* ------ recurring planner rule ------ */
typedef struct {
    int          id;
    bool         enabled;
    bool         pinned;
    bool         is_note;
    RuleType     type;
    unsigned int weekday_mask;      /* bit 0 = Mon .. bit 6 = Sun */
    WeekParity   week_parity;       /* any / odd / even ISO week for RULE_WEEKDAYS */
    int          month;             /* 1..12 for RULE_YEAR_DAY */
    int          day;               /* 1..31 for RULE_MONTH_DAY / RULE_YEAR_DAY */
    bool         clamp_short_month; /* e.g. 31st -> 28/29 Feb or 30 Apr */
    Date         end_date;          /* invalid = no end; inclusive last active day */
    char         tag[MAX_TAG];
    time_t       created_at;
    char         text[MAX_LINE];
} RecurrenceRule;

/* ------ unified visible row descriptor ------ */
typedef enum {
    VIS_GENERAL = 0,
    VIS_DATED,
    VIS_VIRTUAL_DATED,
    VIS_MONTHLY,
    VIS_VIRTUAL_MONTHLY,
    VIS_RULE
} VisKind;

typedef struct {
    VisKind kind;
    int     index;
    Date    date;
    bool    is_month_extra; /* shown in MONTHLY GOALS section inside VIEW_DAILY */
} VisItem;

/* ------ custom tag color (global by tag name) ------ */
typedef struct {
    char tag[MAX_TAG];
    int  color;     /* 1..8 -> C_TAG1..C_TAG8 */
} TagColor;

/* ------ storage file paths ------ */
typedef struct {
    char base_dir[MAX_PATH_LEN];
    char todos_file[MAX_PATH_LEN];
    char dated_file[MAX_PATH_LEN];
    char monthly_file[MAX_PATH_LEN];
    char rules_file[MAX_PATH_LEN];
    char state_file[MAX_PATH_LEN];
    char tags_file[MAX_PATH_LEN];
} AppPaths;

/* ------ complete application state ------ */
typedef struct {
    AppPaths       paths;

    Todo           todos[MAX_TODOS];
    int            todo_count;

    DatedTask      dated[MAX_DATED];
    int            dated_count;

    MonthlyTask    monthly[MAX_MONTHLY];
    int            monthly_count;

    RecurrenceRule rules[MAX_RULES];
    int            rule_count;

    int            next_id;         /* monotonic ID generator */
    Date           last_sync_date;  /* last date planner_sync_to_date ran */

    ViewMode       view;
    Date           active_date;     /* date highlighted in right-pane calendar */
    bool           show_notes[VIEW_COUNT];   /* per-tab note visibility ('z') */
    bool           expand_notes[VIEW_COUNT]; /* per-tab multi-line expand ('Z') */

    int            sel;
    int            list_top;
    char           search[MAX_LINE];
    char           filter_tag[MAX_TAG];

    VisItem        vis[MAX_VIS];
    int            vis_count;
    int            hidden_note_count; /* count of notes currently folded on active tab */

    /* tag cache for active view */
    char           utags[MAX_UTAGS][MAX_TAG];
    int            utag_counts[MAX_UTAGS];
    int            utag_n;
    bool           tags_dirty;

    /* global explicit tag colors (absence = automatic hash color) */
    TagColor       tag_colors[MAX_TAG_COLORS];
    int            tag_color_count;

    /* frame stats for active view (tasks only, excluding notes) */
    int            stat_pend;
    int            stat_done;
    int            stat_pin;
    int            stat_overdue;
    int            stat_total;

    /* status bar notification & celebration */
    char           smsg[256];
    int            smsg_ttl;
    int            celebrate;

    bool           utf8_ok;
    bool           running;
} AppState;

#endif /* MEOWDO_TYPES_H */
