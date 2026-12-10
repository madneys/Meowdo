#ifndef MEOWDO_DATE_UTILS_H
#define MEOWDO_DATE_UTILS_H

#include "types.h"

/* Construct a Date literal */
Date date_make(int year, int month, int day);

/* Return current local system date */
Date date_today(void);

/* Leap year & days-in-month helpers */
bool date_is_leap_year(int year);
int  date_days_in_month(int year, int month);
bool date_is_valid(Date d);

/* Comparisons */
int  date_cmp(Date a, Date b);
bool date_eq(Date a, Date b);
int  month_cmp(int y1, int m1, int y2, int m2);

/* Calendar arithmetic */
Date date_add_days(Date d, int delta_days);
Date date_add_months(Date d, int delta_months);
int  date_days_between(Date from, Date to);

/* Day of week: 0 = Mon, 1 = Tue, ..., 6 = Sun */
int  date_weekday(Date d);

/* ISO-8601 week number (1..53; week 1 contains the first Thursday) */
int  date_iso_week(Date d);

/* Short & full names */
const char *date_weekday_short(int wday_mon0);
const char *date_month_name(int month);
const char *date_month_short(int month);

/* Formatting & parsing */
void date_to_iso(Date d, char *buf, size_t size);       /* "YYYY-MM-DD" */
bool date_from_iso(const char *s, Date *out);           /* "YYYY-MM-DD" or "DD.MM.YYYY" */
bool date_parse_flexible(const char *s, Date ref_date,
                         bool prefer_future, Date *out);/* "28", "25.12", "2026-12-25", "today" */
void date_format_pretty(Date d, char *buf, size_t size);/* "Mon, 23 Nov 2026" */
void date_format_short(Date d, char *buf, size_t size); /* "23 Nov" */
void fmt_timestamp(time_t ts, char *buf, size_t size);  /* "23 Nov 14:30" */

#endif /* MEOWDO_DATE_UTILS_H */
