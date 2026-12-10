#include "date_utils.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *WEEKDAY_SHORT[7] = {
    "Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"
};

static const char *MONTH_NAMES[12] = {
    "January", "February", "March", "April", "May", "June",
    "July", "August", "September", "October", "November", "December"
};

static const char *MONTH_SHORT[12] = {
    "Jan", "Feb", "Mar", "Apr", "May", "Jun",
    "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
};

Date date_make(int year, int month, int day) {
    Date d = { year, month, day };
    return d;
}

Date date_today(void) {
    time_t now = time(NULL);
    struct tm tmbuf;
    struct tm *tm = localtime_r(&now, &tmbuf);
    if (!tm) return date_make(2026, 1, 1);
    return date_make(tm->tm_year + 1900, tm->tm_mon + 1, tm->tm_mday);
}

bool date_is_leap_year(int year) {
    return (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
}

int date_days_in_month(int year, int month) {
    static const int dim[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (month < 1 || month > 12) return 30;
    if (month == 2 && date_is_leap_year(year)) return 29;
    return dim[month - 1];
}

bool date_is_valid(Date d) {
    if (d.year < 1970 || d.year > 9999) return false;
    if (d.month < 1 || d.month > 12) return false;
    int max_d = date_days_in_month(d.year, d.month);
    return d.day >= 1 && d.day <= max_d;
}

int date_cmp(Date a, Date b) {
    if (a.year != b.year)   return (a.year < b.year) ? -1 : 1;
    if (a.month != b.month) return (a.month < b.month) ? -1 : 1;
    if (a.day != b.day)     return (a.day < b.day) ? -1 : 1;
    return 0;
}

bool date_eq(Date a, Date b) {
    return a.year == b.year && a.month == b.month && a.day == b.day;
}

int month_cmp(int y1, int m1, int y2, int m2) {
    if (y1 != y2) return (y1 < y2) ? -1 : 1;
    if (m1 != m2) return (m1 < m2) ? -1 : 1;
    return 0;
}

/* Howard Hinnant's civil-from-days / days-from-civil algorithm (exact proleptic Gregorian) */
static long days_from_civil(int y, int m, int d) {
    y -= (m <= 2) ? 1 : 0;
    const long era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (153 * (unsigned)(m + (m > 2 ? -3 : 9)) + 2) / 5 + (unsigned)d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (long)doe - 719468;
}

static Date civil_from_days(long z) {
    z += 719468;
    const long era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = (unsigned)(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long y = (long)yoe + era * 400;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    const unsigned d = doy - (153 * mp + 2) / 5 + 1;
    const unsigned m = mp + (mp < 10 ? 3 : -9);
    y += (m <= 2) ? 1 : 0;
    return date_make((int)y, (int)m, (int)d);
}

Date date_add_days(Date d, int delta_days) {
    long days = days_from_civil(d.year, d.month, d.day) + (long)delta_days;
    Date res = civil_from_days(days);
    if (res.year < 1970) return date_make(1970, 1, 1);
    if (res.year > 9999) return date_make(9999, 12, 31);
    return res;
}

Date date_add_months(Date d, int delta_months) {
    int total = (d.year * 12 + (d.month - 1)) + delta_months;
    int ny = total / 12;
    int nm = (total % 12) + 1;
    if (nm <= 0) {
        nm += 12;
        ny--;
    }
    if (ny < 1970) { ny = 1970; nm = 1; }
    if (ny > 9999) { ny = 9999; nm = 12; }
    int max_d = date_days_in_month(ny, nm);
    int nd = (d.day > max_d) ? max_d : d.day;
    return date_make(ny, nm, nd);
}

int date_days_between(Date from, Date to) {
    return (int)(days_from_civil(to.year, to.month, to.day) -
                 days_from_civil(from.year, from.month, from.day));
}

int date_weekday(Date d) {
    /* 1970-01-01 (z = 0) was Thursday -> Mon=0..Sun=6 means Thu=3 */
    long z = days_from_civil(d.year, d.month, d.day);
    int w = (int)((z + 3) % 7);
    if (w < 0) w += 7;
    return w;
}

int date_iso_week(Date d) {
    /* Thursday of this Mon-based week decides the ISO week-year */
    int wd = date_weekday(d);
    Date thu = date_add_days(d, 3 - wd);
    int doy = date_days_between(date_make(thu.year, 1, 1), thu) + 1;
    return (doy - 1) / 7 + 1;
}

const char *date_weekday_short(int wday_mon0) {
    if (wday_mon0 < 0 || wday_mon0 > 6) return "???";
    return WEEKDAY_SHORT[wday_mon0];
}

const char *date_month_name(int month) {
    if (month < 1 || month > 12) return "Unknown";
    return MONTH_NAMES[month - 1];
}

const char *date_month_short(int month) {
    if (month < 1 || month > 12) return "???";
    return MONTH_SHORT[month - 1];
}

void date_to_iso(Date d, char *buf, size_t size) {
    snprintf(buf, size, "%04d-%02d-%02d", d.year, d.month, d.day);
}

bool date_from_iso(const char *s, Date *out) {
    if (!s || !out) return false;
    int y = 0, m = 0, d = 0;
    if (sscanf(s, "%d-%d-%d", &y, &m, &d) == 3) {
        Date cand = date_make(y, m, d);
        if (date_is_valid(cand)) { *out = cand; return true; }
    }
    if (sscanf(s, "%d.%d.%d", &d, &m, &y) == 3) {
        Date cand = date_make(y, m, d);
        if (date_is_valid(cand)) { *out = cand; return true; }
    }
    return false;
}

bool date_parse_flexible(const char *s, Date ref_date,
                         bool prefer_future, Date *out) {
    if (!s || !out) return false;
    while (*s && isspace((unsigned char)*s)) s++;
    if (!*s) return false;

    char buf[64];
    size_t len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1])) len--;
    if (len == 0 || len >= sizeof(buf)) return false;
    memcpy(buf, s, len);
    buf[len] = '\0';

    /* Lowercase copy for keyword check ("today", "tomorrow") */
    char low[64];
    for (size_t i = 0; i <= len; i++) low[i] = (char)tolower((unsigned char)buf[i]);
    if (strcmp(low, "today") == 0 || strcmp(low, "tod") == 0) {
        *out = date_today();
        return true;
    }
    if (strcmp(low, "tomorrow") == 0 || strcmp(low, "tom") == 0) {
        *out = date_add_days(date_today(), 1);
        return true;
    }

    /* Replace '.', '/', '-' with spaces and ensure only digits + spaces exist */
    int nums[3] = { 0, 0, 0 };
    int ncount = 0;
    const char *p = buf;
    while (*p) {
        if (!isdigit((unsigned char)*p)) return false;
        if (ncount >= 3) return false;
        char *endp = NULL;
        long val = strtol(p, &endp, 10);
        if (endp == p || val < 1 || val > 9999) return false;
        nums[ncount++] = (int)val;
        p = endp;
        while (*p && (*p == '.' || *p == '/' || *p == '-' || isspace((unsigned char)*p))) {
            p++;
        }
    }

    if (!date_is_valid(ref_date)) ref_date = date_today();

    if (ncount == 1) {
        int day = nums[0];
        if (day < 1 || day > 31) return false;
        Date cand = date_make(ref_date.year, ref_date.month, day);
        if (prefer_future && day < ref_date.day) {
            Date next_m = date_add_months(date_make(ref_date.year, ref_date.month, 1), 1);
            cand = date_make(next_m.year, next_m.month, day);
        }
        if (date_is_valid(cand)) { *out = cand; return true; }
        return false;
    }

    if (ncount == 2) {
        int day = nums[0], mo = nums[1];
        if (mo > 12 && day <= 12) { int tmp = day; day = mo; mo = tmp; }
        Date cand = date_make(ref_date.year, mo, day);
        if (prefer_future && date_is_valid(cand) && date_cmp(cand, ref_date) < 0) {
            Date next_y = date_make(ref_date.year + 1, mo, day);
            if (date_is_valid(next_y)) cand = next_y;
        }
        if (date_is_valid(cand)) { *out = cand; return true; }
        return false;
    }

    if (ncount == 3) {
        int y, m, d;
        if (nums[0] >= 1970) {
            y = nums[0]; m = nums[1]; d = nums[2];
        } else {
            d = nums[0]; m = nums[1];
            y = (nums[2] < 100) ? (2000 + nums[2]) : nums[2];
        }
        Date cand = date_make(y, m, d);
        if (date_is_valid(cand)) { *out = cand; return true; }
    }
    return false;
}

void date_format_pretty(Date d, char *buf, size_t size) {
    int wd = date_weekday(d);
    snprintf(buf, size, "%s, %02d %s %04d",
             date_weekday_short(wd), d.day, date_month_short(d.month), d.year);
}

void date_format_short(Date d, char *buf, size_t size) {
    snprintf(buf, size, "%02d %s", d.day, date_month_short(d.month));
}

void fmt_timestamp(time_t ts, char *buf, size_t size) {
    if (!ts) {
        snprintf(buf, size, "-");
        return;
    }
    struct tm tmbuf;
    struct tm *tm = localtime_r(&ts, &tmbuf);
    if (tm) strftime(buf, size, "%d %b %H:%M", tm);
    else    snprintf(buf, size, "?");
}
