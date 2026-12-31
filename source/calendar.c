#define _DEFAULT_SOURCE   /* not _GNU_SOURCE: it binds sscanf/strtol to glibc 2.38 symbols the reader lacks */
#include "calendar.h"
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

const char *const cal_weekday_names[7] = {
    "sunday", "monday", "tuesday", "wednesday", "thursday", "friday", "saturday"};
const char *const cal_month_names[13] = {
    "", "january", "february", "march", "april", "may", "june", "july",
    "august", "september", "october", "november", "december"};
static const char *const short_names[7] = {"su", "mo", "tu", "we", "th", "fr", "sa"};

/* ---------------------------------------------------------------- dates */

/* Howard Hinnant's days_from_civil / civil_from_days. */
long cal_days_from_civil(int y, int m, int d) {
    y -= m <= 2;
    long era = (y >= 0 ? y : y - 399) / 400;
    long yoe = y - era * 400;
    long doy = (153L * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

CivilDate cal_civil_from_days(long z) {
    z += 719468;
    long era = (z >= 0 ? z : z - 146096) / 146097;
    long doe = z - era * 146097;
    long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long y = yoe + era * 400;
    long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    long mp = (5 * doy + 2) / 153;
    long d = doy - (153 * mp + 2) / 5 + 1;
    long m = mp + (mp < 10 ? 3 : -9);
    CivilDate c = {(int)(y + (m <= 2)), (int)m, (int)d};
    return c;
}

int cal_weekday(long days) {
    long w = (days + 4) % 7;   /* 1970-01-01 was a Thursday */
    return (int)(w < 0 ? w + 7 : w);
}

long cal_week_start(long day, int monday_first) {
    int wd = cal_weekday(day);
    return day - (monday_first ? (wd + 6) % 7 : wd);
}

int cal_days_in_month(int y, int m) {
    static const int dim[13] = {0, 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (m < 1 || m > 12) return 0;
    if (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0)) return 29;
    return dim[m];
}

long cal_today(void) {
    time_t now = time(NULL);
    struct tm tm;
    if (!localtime_r(&now, &tm)) return (long)(now / 86400);
    return cal_days_from_civil(tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
}

static void trim_lower(const char *in, char *out, size_t size) {
    while (*in && isspace((unsigned char)*in)) in++;
    size_t n = 0;
    for (; *in && n + 1 < size; in++) out[n++] = (char)tolower((unsigned char)*in);
    while (n && isspace((unsigned char)out[n - 1])) n--;
    out[n] = 0;
}

/* A word that is at least 3 letters and starts a name in NAMES[first..first+count), such as
 * "dec", "sept" or "december": its index, or -1. */
static int match_name(const char *word, const char *const *names, int first, int count) {
    size_t len = strlen(word);
    if (len < 3) return -1;
    for (int i = first; i < first + count; i++)
        if (!strncmp(names[i], word, len)) return i;
    return -1;
}

typedef struct { int number; long value; int width; char word[16]; } DateToken;

/* Splits "dec 25th, 2026" into tokens; separators are space / - . , and an ordinal suffix
 * (st, nd, rd, th) after a number is dropped. Returns the count, or -1. */
static int date_tokens(const char *s, DateToken *tok, int max) {
    int n = 0;
    while (*s) {
        if (strchr(" /-.,", *s)) { s++; continue; }
        if (n == max) return -1;
        DateToken *t = &tok[n++];
        memset(t, 0, sizeof *t);
        if (isdigit((unsigned char)*s)) {
            t->number = 1;
            while (isdigit((unsigned char)*s)) {
                if (++t->width > 4) return -1;
                t->value = t->value * 10 + (*s++ - '0');
            }
            if ((!strncmp(s, "st", 2) || !strncmp(s, "nd", 2) || !strncmp(s, "rd", 2) || !strncmp(s, "th", 2))
                && (!s[2] || strchr(" /-.,", s[2])))
                s += 2;
        } else if (isalpha((unsigned char)*s)) {
            size_t len = 0;
            while (isalpha((unsigned char)*s)) {
                if (len + 1 >= sizeof t->word) return -1;
                t->word[len++] = *s++;
            }
        } else {
            return -1;
        }
    }
    return n;
}

long cal_add_months(long day, int months) {
    CivilDate c = cal_civil_from_days(day);
    long m = (long)c.year * 12 + (c.month - 1) + months;
    int y = (int)(m >= 0 ? m / 12 : (m - 11) / 12), mo = (int)(m - (long)y * 12) + 1;
    int d = c.day, last = cal_days_in_month(y, mo);
    return cal_days_from_civil(y, mo, d > last ? last : d);   /* Jan 31 + 1 month: Feb 28/29 */
}

long cal_move(long day, int count, char unit) {
    switch (unit) {
    case 'd': return day + count;
    case 'w': return day + 7L * count;
    case 'm': return cal_add_months(day, count);
    case 'y': return cal_add_months(day, 12 * count);
    default: return day;
    }
}

/* A unit word or letter: d day, w week, m month, y year; 0 if not one. */
static char unit_of(const char *w) {
    static const struct { const char *word; char unit; } units[] = {
        {"d", 'd'}, {"day", 'd'}, {"days", 'd'}, {"w", 'w'}, {"wk", 'w'}, {"week", 'w'},
        {"weeks", 'w'}, {"m", 'm'}, {"mo", 'm'}, {"month", 'm'}, {"months", 'm'}, {"y", 'y'},
        {"yr", 'y'}, {"year", 'y'}, {"years", 'y'}};
    for (size_t i = 0; i < sizeof units / sizeof *units; i++)
        if (!strcmp(w, units[i].word)) return units[i].unit;
    return 0;
}

/* Relative dates: "f2w", "b2y", "+3d", "-1m", "in 3 days", "3 days", "2 weeks ago",
 * "next week", "last month", "next year". 1 and *DAYS when S is one, 0 when it isn't. */
static int parse_relative(const char *s, long today, long *days) {
    /* f2w / b2y / +3d / -1m, written together. */
    if ((s[0] == 'f' || s[0] == 'b' || s[0] == '+' || s[0] == '-') && isdigit((unsigned char)s[1])) {
        int sign = (s[0] == 'f' || s[0] == '+') ? 1 : -1;
        const char *p = s + 1;
        long n = 0;
        while (isdigit((unsigned char)*p) && n < 10000) n = n * 10 + (*p++ - '0');
        while (*p == ' ') p++;
        char unit = unit_of(p);
        if (unit && n <= 1000) { *days = cal_move(today, (int)(sign * n), unit); return 1; }
        return 0;
    }
    char word[4][16];
    int n = 0;
    const char *p = s;
    while (*p && n < 4) {
        while (*p == ' ') p++;
        if (!*p) break;
        size_t len = 0;
        while (*p && *p != ' ' && len + 1 < sizeof word[n]) word[n][len++] = *p++;
        word[n++][len] = 0;
        while (*p && *p != ' ') p++;
    }
    if (*p || n < 2) return 0;
    /* next week, last month, this year... */
    if (n == 2 && unit_of(word[1]) && word[1][1]) {
        int step = !strcmp(word[0], "next") ? 1 : !strcmp(word[0], "last") || !strcmp(word[0], "previous") ? -1 : 0;
        if (step) {
            *days = cal_move(today, step, unit_of(word[1]));
            return 1;
        }
    }
    /* in 3 days, 3 days, 2 weeks ago, a week ago */
    int at = !strcmp(word[0], "in") ? 1 : 0;
    int ago = !strcmp(word[n - 1], "ago");
    if (n - at - ago != 2) return 0;
    long count = 0;
    const char *num = word[at];
    if (!strcmp(num, "a") || !strcmp(num, "one")) count = 1;
    else {
        for (const char *q = num; *q; q++) {
            if (!isdigit((unsigned char)*q) || count > 1000) return 0;
            count = count * 10 + (*q - '0');
        }
    }
    char unit = unit_of(word[at + 1]);
    if (!unit || !word[at + 1][1] || (at && ago) || count > 1000) return 0;
    *days = cal_move(today, (int)(ago ? -count : count), unit);
    return 1;
}

int cal_parse_date(const char *text, long today, long *days) {
    char s[64];
    trim_lower(text, s, sizeof s);
    if (parse_relative(s, today, days)) return 0;
    DateToken tok[4];
    int n = date_tokens(s, tok, 4);
    if (n <= 0) return -1;

    /* Words on their own: today, tomorrow, yesterday, a weekday, "next" and a weekday. */
    if (!tok[0].number && (n == 1 || (n == 2 && !tok[1].number && !strcmp(tok[0].word, "next")))) {
        const char *w = tok[n - 1].word;
        if (n == 1 && !strcmp(w, "today")) { *days = today; return 0; }
        if (n == 1 && !strcmp(w, "tomorrow")) { *days = today + 1; return 0; }
        if (n == 1 && !strcmp(w, "yesterday")) { *days = today - 1; return 0; }
        int wd = match_name(w, cal_weekday_names, 0, 7);
        if (wd < 0) return -1;
        /* "friday" is the coming friday (today if it is friday); "next friday" the one after. */
        *days = today + (wd - cal_weekday(today) + 7) % 7 + (n == 2 ? 7 : 0);
        return 0;
    }

    long y = -1, m = -1, d = -1;
    int year_width = 4, month_at = -1;
    for (int i = 0; i < n; i++)
        if (!tok[i].number) {
            if (month_at >= 0) return -1;
            month_at = i;
            if ((m = match_name(tok[i].word, cal_month_names, 1, 12)) < 0) return -1;
        }
    if (month_at >= 0) {
        /* december 25 [2026]  or  25 december [2026] */
        if (n < 2 || n > 3 || month_at > 1) return -1;
        int day_at = month_at == 0 ? 1 : 0;
        if (!tok[day_at].number || tok[day_at].width > 2) return -1;
        d = tok[day_at].value;
        if (n == 3) {
            if (!tok[2].number || (tok[2].width != 2 && tok[2].width != 4)) return -1;
            y = tok[2].value;
            year_width = tok[2].width;
        }
    } else if (n >= 2 && n <= 3 && tok[0].width == 4) {
        if (n != 3) return -1;                       /* 2026-12-25 */
        y = tok[0].value; m = tok[1].value; d = tok[2].value;
    } else if (n >= 2 && n <= 3) {                   /* 12/25 or 12/25/2026 */
        if (tok[0].width > 2 || tok[1].width > 2) return -1;
        m = tok[0].value; d = tok[1].value;
        if (n == 3) {
            if (tok[2].width != 2 && tok[2].width != 4) return -1;
            y = tok[2].value;
            year_width = tok[2].width;
        }
    } else {
        return -1;
    }
    if (y >= 0 && year_width == 2) y += 2000;
    int roll = y < 0;
    if (roll) y = cal_civil_from_days(today).year;
    if (y < 1900 || y > 2200 || m < 1 || m > 12 || d < 1 || d > cal_days_in_month((int)y, (int)m))
        return -1;
    long result = cal_days_from_civil((int)y, (int)m, (int)d);
    /* Without a year, a date already past this year means next year (1/5 typed in December). */
    if (roll && result < today && d <= cal_days_in_month((int)y + 1, (int)m))
        result = cal_days_from_civil((int)y + 1, (int)m, (int)d);
    *days = result;
    return 0;
}

int cal_parse_time(const char *text, int *minutes) {
    char s[64];
    trim_lower(text, s, sizeof s);
    if (!*s) return 1;
    if (!strcmp(s, "noon")) { *minutes = 720; return 0; }
    if (!strcmp(s, "midnight")) { *minutes = 0; return 0; }

    const char *p = s;
    char digits[5];
    int nd = 0, hour, minute = 0;
    while (isdigit((unsigned char)*p) && nd < 4) digits[nd++] = *p++;
    if (!nd || isdigit((unsigned char)*p)) return -1;
    digits[nd] = 0;
    if ((*p == ':' || *p == '.') && nd <= 2 && isdigit((unsigned char)p[1])) {
        hour = atoi(digits);
        p++;
        if (!isdigit((unsigned char)p[0]) || !isdigit((unsigned char)p[1]) || isdigit((unsigned char)p[2]))
            return -1;
        minute = (p[0] - '0') * 10 + (p[1] - '0');
        p += 2;
    } else if (nd <= 2) {
        hour = atoi(digits);
    } else {
        minute = atoi(digits + nd - 2);
        digits[nd - 2] = 0;
        hour = atoi(digits);
    }
    while (*p == ' ') p++;
    int suffix = 0;   /* 1 am, 2 pm */
    if (*p == 'a' || *p == 'p') {
        suffix = *p == 'a' ? 1 : 2;
        p++;
        if (*p == '.') p++;
        if (*p == 'm') p++;
        if (*p == '.') p++;
    }
    while (*p == ' ') p++;
    if (*p || minute > 59) return -1;
    if (suffix) {
        if (hour < 1 || hour > 12) return -1;
        hour %= 12;
        if (suffix == 2) hour += 12;
    } else if (hour > 23) {
        return -1;
    }
    *minutes = hour * 60 + minute;
    return 0;
}

void cal_format_time(int minutes, int clock24, char *out, size_t size) {
    if (minutes == ALL_DAY) { snprintf(out, size, "all day"); return; }
    int h = minutes / 60, m = minutes % 60;
    if (clock24) snprintf(out, size, "%02d:%02d", h, m);
    else snprintf(out, size, "%d:%02d %s", h % 12 ? h % 12 : 12, m, h < 12 ? "am" : "pm");
}

void cal_format_date_short(long day, char *out, size_t size) {
    CivilDate c = cal_civil_from_days(day);
    snprintf(out, size, "%02d/%02d/%04d", c.month, c.day, c.year);
}

void cal_format_date_long(long day, char *out, size_t size) {
    CivilDate c = cal_civil_from_days(day);
    snprintf(out, size, "%s %s %d %d", cal_weekday_names[cal_weekday(day)],
             cal_month_names[c.month], c.day, c.year);
}

/* ---------------------------------------------------------------- appointments */

void cal_init(Calendar *cal) { memset(cal, 0, sizeof *cal); cal->next_id = 1; }

void cal_free(Calendar *cal) { free(cal->items); cal_init(cal); }

static void copy_clean(char *dst, size_t size, const char *src) {
    size_t n = 0;
    if (src)
        for (; *src && n + 1 < size; src++) {
            unsigned char c = (unsigned char)*src;
            dst[n++] = (c < 32 || c == 127) ? ' ' : (char)c;   /* no tabs or line breaks on disk */
        }
    /* After truncation, don't leave half a UTF-8 sequence at the end. */
    if (src && *src && n) {
        size_t lead = n;
        while (lead && ((unsigned char)dst[lead - 1] & 0xC0) == 0x80) lead--;
        if (lead) {
            unsigned char c = (unsigned char)dst[lead - 1];
            size_t need = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
            if (n - (lead - 1) < need) n = lead - 1;
        }
    }
    while (n && dst[n - 1] == ' ') n--;
    size_t start = 0;
    while (start < n && dst[start] == ' ') start++;
    memmove(dst, dst + start, n - start);
    dst[n - start] = 0;
}

static int compare(const void *a, const void *b) {
    const Appointment *x = a, *y = b;
    if (x->day != y->day) return x->day < y->day ? -1 : 1;
    if (x->minute != y->minute) return x->minute < y->minute ? -1 : 1;
    return x->id < y->id ? -1 : x->id > y->id;
}

static void sort(Calendar *cal) {
    if (cal->count > 1) qsort(cal->items, cal->count, sizeof *cal->items, compare);
}

static Appointment *append(Calendar *cal) {
    if (cal->count == cal->capacity) {
        size_t cap = cal->capacity ? cal->capacity * 2 : 32;
        Appointment *grown = realloc(cal->items, cap * sizeof *grown);
        if (!grown) return NULL;
        cal->items = grown;
        cal->capacity = cap;
    }
    Appointment *a = &cal->items[cal->count++];
    memset(a, 0, sizeof *a);
    a->id = cal->next_id++;
    a->remind = REMIND_DEFAULT;
    return a;
}

uint32_t cal_add(Calendar *cal, long day, int minute, const char *title, const char *note) {
    Appointment *a = append(cal);
    if (!a) return 0;
    a->day = day;
    a->minute = minute;
    copy_clean(a->title, sizeof a->title, title);
    copy_clean(a->note, sizeof a->note, note);
    uint32_t id = a->id;
    sort(cal);
    return id;
}

uint32_t cal_append(Calendar *cal, long day, int minute, const char *title, const char *note, uint8_t source) {
    Appointment *a = append(cal);
    if (!a) return 0;
    a->day = day;
    a->minute = minute;
    a->source = source;
    copy_clean(a->title, sizeof a->title, title);
    copy_clean(a->note, sizeof a->note, note);
    return a->id;
}

void cal_sort(Calendar *cal) { sort(cal); }

int cal_set_repeat(Calendar *cal, uint32_t id, int repeat, int days, long until, int count) {
    Appointment *a = cal_find(cal, id);
    if (!a) return -1;
    a->repeat = (uint8_t)(repeat > 0 && repeat < REPEAT_KINDS ? repeat : REPEAT_NEVER);
    a->days = a->repeat == REPEAT_WEEKLY_DAYS ? (uint8_t)(days & 0x7F) : 0;
    if (a->repeat == REPEAT_WEEKLY_DAYS && !a->days) a->repeat = REPEAT_WEEKLY;
    if (a->repeat && !a->uid) a->uid = cal_new_uid(cal);
    a->until = a->repeat ? until : 0;
    a->count = a->repeat && !until ? count : 0;
    if (!a->repeat) a->nex = 0;
    return 0;
}

int cal_add_exdate(Calendar *cal, uint32_t id, long day) {
    Appointment *a = cal_find(cal, id);
    if (!a || !a->repeat) return -1;
    for (int k = 0; k < a->nex; k++) if (a->ex[k] == day) return 0;
    if (a->nex < sizeof a->ex / sizeof *a->ex) { a->ex[a->nex++] = day; return 0; }
    /* Full: drop the oldest, which is the least likely to matter. */
    int oldest = 0;
    for (int k = 1; k < a->nex; k++) if (a->ex[k] < a->ex[oldest]) oldest = k;
    a->ex[oldest] = day;
    return 0;
}

static const char *const ordinals[] = {"", "1st", "2nd", "3rd", "4th", "last"};

/* Which weekday of its month DAY is: 1..4, or 5 for the last (a 5th is always the last). */
static int nth_in_month(long day) {
    CivilDate c = cal_civil_from_days(day);
    int nth = (c.day - 1) / 7 + 1;
    if (nth >= 4 && c.day + 7 > cal_days_in_month(c.year, c.month)) nth = 5;
    return nth;
}

/* "tuesday and thursday", "monday, wednesday and friday" */
static void days_text(int days, char *out, size_t size) {
    int n = 0, total = 0;
    for (int i = 0; i < 7; i++) total += (days >> i) & 1;
    size_t len = 0;
    out[0] = 0;
    for (int k = 0; k < 7; k++) {
        int i = (k + 1) % 7;   /* monday first, sunday last */
        if (!((days >> i) & 1)) continue;
        n++;
        const char *sep = n == 1 ? "" : n == total ? " and " : ", ";
        int w = snprintf(out + len, size - len, "%s%s", sep, cal_weekday_names[i]);
        if (w > 0 && (size_t)w < size - len) len += (size_t)w;
    }
}

void cal_repeat_text(int repeat, int days, long day, char *out, size_t size) {
    CivilDate c = cal_civil_from_days(day);
    if (repeat == REPEAT_WEEKLY_DAYS) {
        char list[96];
        days_text(days, list, sizeof list);
        snprintf(out, size, "every week on %s", list);
        return;
    }
    switch (repeat) {
    case REPEAT_DAILY: snprintf(out, size, "every day"); break;
    case REPEAT_WEEKDAYS: snprintf(out, size, "every weekday"); break;
    case REPEAT_WEEKLY: snprintf(out, size, "every week on %s", cal_weekday_names[cal_weekday(day)]); break;
    case REPEAT_FORTNIGHTLY: snprintf(out, size, "every 2 weeks on %s", cal_weekday_names[cal_weekday(day)]); break;
    case REPEAT_MONTHLY_DATE: snprintf(out, size, "every month on the %d%s", c.day,
                                       c.day % 10 == 1 && c.day != 11 ? "st" : c.day % 10 == 2 && c.day != 12 ? "nd" :
                                       c.day % 10 == 3 && c.day != 13 ? "rd" : "th"); break;
    case REPEAT_MONTHLY_WEEKDAY: snprintf(out, size, "every month on the %s %s", ordinals[nth_in_month(day)],
                                          cal_weekday_names[cal_weekday(day)]); break;
    case REPEAT_YEARLY: snprintf(out, size, "every year on %s %d", cal_month_names[c.month], c.day); break;
    default: snprintf(out, size, "never"); break;
    }
}

void cal_repeat_rule(int repeat, int days, long day, char *out, size_t size) {
    static const char *const codes[7] = {"SU", "MO", "TU", "WE", "TH", "FR", "SA"};
    int nth = nth_in_month(day);
    if (repeat == REPEAT_WEEKLY_DAYS) {
        size_t len = (size_t)snprintf(out, size, "FREQ=WEEKLY;BYDAY=");
        int first = 1;
        for (int i = 0; i < 7 && len < size; i++)
            if ((days >> i) & 1) {
                int w = snprintf(out + len, size - len, "%s%s", first ? "" : ",", codes[i]);
                if (w > 0) len += (size_t)w;
                first = 0;
            }
        return;
    }
    switch (repeat) {
    case REPEAT_DAILY: snprintf(out, size, "FREQ=DAILY"); break;
    case REPEAT_WEEKDAYS: snprintf(out, size, "FREQ=WEEKLY;BYDAY=MO,TU,WE,TH,FR"); break;
    case REPEAT_WEEKLY: snprintf(out, size, "FREQ=WEEKLY"); break;
    case REPEAT_FORTNIGHTLY: snprintf(out, size, "FREQ=WEEKLY;INTERVAL=2"); break;
    case REPEAT_MONTHLY_DATE: snprintf(out, size, "FREQ=MONTHLY"); break;
    case REPEAT_MONTHLY_WEEKDAY: snprintf(out, size, "FREQ=MONTHLY;BYDAY=%d%s", nth == 5 ? -1 : nth,
                                          codes[cal_weekday(day)]); break;
    case REPEAT_YEARLY: snprintf(out, size, "FREQ=YEARLY"); break;
    default: out[0] = 0; break;
    }
}

void cal_clear(Calendar *cal) { cal->count = 0; }

Appointment *cal_find(Calendar *cal, uint32_t id) {
    for (size_t i = 0; i < cal->count; i++)
        if (cal->items[i].id == id) return &cal->items[i];
    return NULL;
}

int cal_update(Calendar *cal, uint32_t id, long day, int minute, const char *title, const char *note) {
    Appointment *a = cal_find(cal, id);
    if (!a) return -1;
    a->day = day;
    a->minute = minute;
    copy_clean(a->title, sizeof a->title, title);
    copy_clean(a->note, sizeof a->note, note);
    sort(cal);
    return 0;
}

int cal_remove(Calendar *cal, uint32_t id) {
    Appointment *a = cal_find(cal, id);
    if (!a) return -1;
    size_t i = (size_t)(a - cal->items);
    memmove(a, a + 1, (cal->count - i - 1) * sizeof *a);
    cal->count--;
    return 0;
}

size_t cal_count_on(const Calendar *cal, long day) {
    size_t n = 0;
    for (size_t i = 0; i < cal->count; i++) n += cal->items[i].day == day;
    return n;
}

size_t cal_list_day(Calendar *cal, long day, Appointment **out, size_t max) {
    size_t n = 0;
    for (size_t i = 0; i < cal->count; i++)
        if (cal->items[i].day == day) {
            if (n < max) out[n] = &cal->items[i];
            n++;
        }
    return n;
}

/* File format, one appointment per line, UTF-8, tab separated:
 *   2026-12-05<TAB>09:30<TAB>title<TAB>note      ("-" instead of a time for all day) */
int cal_load(Calendar *cal, const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) return errno == ENOENT ? 0 : -1;
    char line[TITLE_MAX + NOTE_MAX + 1024];
    while (fgets(line, sizeof line, f)) {
        size_t len = strlen(line);
        if (len && line[len - 1] != '\n' && !feof(f)) {     /* overlong line: skip the rest */
            int c;
            while ((c = fgetc(f)) != EOF && c != '\n') {}
        }
        line[strcspn(line, "\r\n")] = 0;
        char *field[10] = {line, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL};
        for (int i = 1; i < 10; i++) {
            char *tab = field[i - 1] ? strchr(field[i - 1], '\t') : NULL;
            if (!tab) break;
            *tab = 0;
            field[i] = tab + 1;
        }
        if (!field[2]) continue;
        int y, m, d, hh, mm, minute;
        char extra;
        if (sscanf(field[0], "%4d-%2d-%2d%c", &y, &m, &d, &extra) != 3) continue;
        if (m < 1 || m > 12 || d < 1 || d > cal_days_in_month(y, m)) continue;
        if (!strcmp(field[1], "-")) minute = ALL_DAY;
        else if (sscanf(field[1], "%2d:%2d%c", &hh, &mm, &extra) == 2 && hh >= 0 && hh < 24 && mm >= 0 && mm < 60)
            minute = hh * 60 + mm;
        else continue;
        Appointment *a = append(cal);
        if (!a) { fclose(f); return -1; }
        a->day = cal_days_from_civil(y, m, d);
        a->minute = minute;
        copy_clean(a->title, sizeof a->title, field[2]);
        copy_clean(a->note, sizeof a->note, field[3]);
        /* Repeating: kind, "until:YYYY-MM-DD" or "count:N" (or empty), "YYYY-MM-DD,..." left out. */
        if (field[4]) {
            int kind = atoi(field[4]);
            if (kind > 0 && kind < REPEAT_KINDS) a->repeat = (uint8_t)kind;
            const char *colon = strchr(field[4], ':');
            if (colon) a->days = (uint8_t)(atoi(colon + 1) & 0x7F);
            if (a->repeat == REPEAT_WEEKLY_DAYS && !a->days) a->repeat = REPEAT_WEEKLY;
        }
        if (field[7]) a->uid = (uint32_t)strtoul(field[7], NULL, 10);
        if (field[8]) a->from = (uint32_t)strtoul(field[8], NULL, 10);
        if (field[9] && *field[9]) {
            int r = atoi(field[9]);
            if (r == REMIND_NONE || (r >= 0 && r <= 7 * 1440)) a->remind = r;
        }
        if (a->repeat && field[5]) {
            if (sscanf(field[5], "until:%4d-%2d-%2d", &y, &m, &d) == 3 && m >= 1 && m <= 12 && d >= 1 &&
                d <= cal_days_in_month(y, m))
                a->until = cal_days_from_civil(y, m, d);
            else if (!strncmp(field[5], "count:", 6) && atoi(field[5] + 6) > 0)
                a->count = atoi(field[5] + 6);
        }
        if (a->repeat && field[6])
            for (char *p = field[6]; *p && a->nex < sizeof a->ex / sizeof *a->ex;) {
                if (sscanf(p, "%4d-%2d-%2d", &y, &m, &d) == 3 && m >= 1 && m <= 12 && d >= 1 &&
                    d <= cal_days_in_month(y, m))
                    a->ex[a->nex++] = cal_days_from_civil(y, m, d);
                char *comma = strchr(p, ',');
                if (!comma) break;
                p = comma + 1;
            }
    }
    int failed = ferror(f);
    fclose(f);
    sort(cal);
    return failed ? -1 : 0;
}

int cal_save(const Calendar *cal, const char *path) {
    char tmp[4096];
    if (snprintf(tmp, sizeof tmp, "%s.tmp", path) >= (int)sizeof tmp) return -1;
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0) return -1;
    FILE *f = fdopen(fd, "w");
    if (!f) { close(fd); unlink(tmp); return -1; }
    for (size_t i = 0; i < cal->count; i++) {
        const Appointment *a = &cal->items[i];
        CivilDate c = cal_civil_from_days(a->day);
        char when[16];
        if (a->minute == ALL_DAY) strcpy(when, "-");
        else snprintf(when, sizeof when, "%02d:%02d", a->minute / 60, a->minute % 60);
        fprintf(f, "%04d-%02d-%02d\t%s\t%s\t%s", c.year, c.month, c.day, when, a->title, a->note);
        if (a->repeat || a->from || a->remind != REMIND_DEFAULT) {
            if (a->repeat == REPEAT_WEEKLY_DAYS) fprintf(f, "\t%d:%d\t", a->repeat, a->days);
            else fprintf(f, "\t%d\t", a->repeat);
            if (a->until) {
                CivilDate u = cal_civil_from_days(a->until);
                fprintf(f, "until:%04d-%02d-%02d", u.year, u.month, u.day);
            } else if (a->count) {
                fprintf(f, "count:%d", a->count);
            }
            fputc('\t', f);
            for (int k = 0; k < a->nex; k++) {
                CivilDate x = cal_civil_from_days(a->ex[k]);
                fprintf(f, "%s%04d-%02d-%02d", k ? "," : "", x.year, x.month, x.day);
            }
            fprintf(f, "\t%u\t%u\t", (unsigned)a->uid, (unsigned)a->from);
            if (a->remind != REMIND_DEFAULT) fprintf(f, "%d", a->remind);
        }
        fputc('\n', f);
    }
    int failed = fflush(f) != 0 || fsync(fd) != 0;
    failed |= fclose(f) != 0;
    if (failed || rename(tmp, path) != 0) { unlink(tmp); return -1; }
    return 0;
}

/* ---------------------------------------------------------------- week line */

void cal_week_line(const Calendar *cal, const Calendar *extra, long week_start, long today, int show_names,
                   char text[WEEK_CELLS + 1], uint8_t dots[WEEK_CELLS]) {
    memset(text, ' ', WEEK_CELLS);
    text[WEEK_CELLS] = 0;
    memset(dots, 0, WEEK_CELLS);
    for (int i = 0; i < 7; i++) {
        long day = week_start + i;
        char slot[3];
        if (show_names) memcpy(slot, short_names[cal_weekday(day)], 2);
        else snprintf(slot, sizeof slot, "%2d", cal_civil_from_days(day).day);
        text[3 * i] = slot[0];
        text[3 * i + 1] = slot[1];
        size_t any = cal_count_on(cal, day) + (extra ? cal_count_on(extra, day) : 0);
        uint8_t mark = (any ? 0x40 : 0) | (day == today ? 0x80 : 0);
        dots[3 * i] |= mark;
        dots[3 * i + 1] |= mark;
    }
}

int cal_route_to_day(unsigned cell) {
    return cell < WEEK_CELLS ? (int)(cell / 3) : -1;
}

void cal_week_speech(const Calendar *cal, const Calendar *extra, long week_start, long today, char *out, size_t size) {
    CivilDate a = cal_civil_from_days(week_start), b = cal_civil_from_days(week_start + 6);
    size_t n = 0;
#define ADD(...) do { if (n < size) { int w = snprintf(out + n, size - n, __VA_ARGS__); if (w > 0) n += (size_t)w; } } while (0)
    if (a.month == b.month)
        ADD("%s %d to %d %d.", cal_month_names[a.month], a.day, b.day, b.year);
    else if (a.year == b.year)
        ADD("%s %d to %s %d %d.", cal_month_names[a.month], a.day, cal_month_names[b.month], b.day, b.year);
    else
        ADD("%s %d %d to %s %d %d.", cal_month_names[a.month], a.day, a.year,
            cal_month_names[b.month], b.day, b.year);
    if (today >= week_start && today < week_start + 7)
        ADD(" Today is %s.", cal_weekday_names[cal_weekday(today)]);
    int any = 0;
    for (int i = 0; i < 7; i++) {
        size_t count = cal_count_on(cal, week_start + i) + (extra ? cal_count_on(extra, week_start + i) : 0);
        if (!count) continue;
        ADD("%s %s %zu", any ? "," : " Appointments:", cal_weekday_names[cal_weekday(week_start + i)], count);
        any = 1;
    }
    ADD("%s", any ? "." : " No appointments.");
    if (size && out[0] >= 'a' && out[0] <= 'z') out[0] = (char)(out[0] - 'a' + 'A');   /* the month starts the sentence */
#undef ADD
}

int cal_parse_relative(const char *text, long from, long *days) {
    char s[64];
    trim_lower(text, s, sizeof s);
    return parse_relative(s, from, days) ? 0 : -1;
}

int cal_parse_days(const char *text) {
    int days = 0;
    const char *p = text;
    while (*p) {
        while (*p && !isalpha((unsigned char)*p)) p++;
        if (!*p) break;
        char word[16];
        size_t n = 0;
        while (isalpha((unsigned char)*p)) {
            if (n + 1 < sizeof word) word[n++] = (char)tolower((unsigned char)*p);
            p++;
        }
        word[n] = 0;
        if (!strcmp(word, "and")) continue;
        int found = -1;
        for (int i = 0; i < 7 && found < 0; i++)
            if (n >= 2 && !strncmp(cal_weekday_names[i], word, n)) found = i;
        if (found < 0) return -1;
        days |= 1 << found;
    }
    return days;
}

uint32_t cal_new_uid(const Calendar *cal) {
    uint32_t top = 0;
    for (size_t i = 0; i < cal->count; i++) {
        if (cal->items[i].uid > top) top = cal->items[i].uid;
        if (cal->items[i].from > top) top = cal->items[i].from;
    }
    return top + 1;
}

size_t cal_count_from(const Calendar *cal, uint32_t uid) {
    size_t n = 0;
    if (uid) for (size_t i = 0; i < cal->count; i++) n += cal->items[i].from == uid;
    return n;
}

size_t cal_remove_from(Calendar *cal, uint32_t uid) {
    size_t n = 0, out = 0;
    if (!uid) return 0;
    for (size_t i = 0; i < cal->count; i++) {
        if (cal->items[i].from == uid) { n++; continue; }
        if (out != i) cal->items[out] = cal->items[i];
        out++;
    }
    cal->count = out;
    return n;
}

/* ---------------------------------------------------------------- reminders */

int cal_reminder_lead(const Appointment *a, int default_lead, int outside_on) {
    if (a->source && !outside_on) return -1;
    if (a->remind != REMIND_DEFAULT) return a->remind;                /* none (-1), or a lead */
    return a->minute == ALL_DAY ? -1 : default_lead;
}

static uint32_t reminder_key(const Appointment *a) {
    uint32_t h = 2166136261u;
    for (const char *p = a->title; *p; p++) h = (h ^ (uint8_t)*p) * 16777619u;
    long long parts[3] = {a->day, a->minute, a->source};
    for (int i = 0; i < 3; i++)
        for (int b = 0; b < 8; b++) h = (h ^ (uint8_t)(parts[i] >> (8 * b))) * 16777619u;
    return h ? h : 1;
}

static int by_at(const void *x, const void *y) {
    const Reminder *a = x, *b = y;
    return a->at < b->at ? -1 : a->at > b->at;
}

static void collect(const Calendar *cal, long long from, long long to, int default_lead, int outside_on,
                    Reminder *out, size_t max, size_t *n) {
    if (!cal) return;
    for (size_t i = 0; i < cal->count; i++) {
        const Appointment *a = &cal->items[i];
        int lead = cal_reminder_lead(a, default_lead, outside_on);
        if (lead < 0) continue;
        long long start = (long long)a->day * 1440 + (a->minute == ALL_DAY ? REMIND_ALL_DAY_MINUTE : a->minute);
        long long at = start - lead;
        if (at <= from || at > to) continue;
        if (*n < max) {
            Reminder *r = &out[*n];
            r->at = at;
            r->day = a->day;
            r->minute = a->minute;
            r->lead = lead;
            r->source = a->source;
            r->key = reminder_key(a);
            snprintf(r->title, sizeof r->title, "%s", a->title[0] ? a->title : "Untitled");
        }
        (*n)++;
    }
}

size_t cal_reminders_between(const Calendar *view, const Calendar *ext, long long from, long long to,
                             int default_lead, int outside_on, Reminder *out, size_t max) {
    size_t n = 0;
    collect(view, from, to, default_lead, 1, out, max, &n);
    collect(ext, from, to, default_lead, outside_on, out, max, &n);
    if (out && n) qsort(out, n < max ? n : max, sizeof *out, by_at);
    return n;
}

void cal_reminder_text(const Reminder *r, long long now, int clock24, char *out, size_t size) {
    long long start = (long long)r->day * 1440 + (r->minute == ALL_DAY ? REMIND_ALL_DAY_MINUTE : r->minute);
    long long left = start - now;
    char when[96];
    long today = (long)(now / 1440);
    if (r->minute == ALL_DAY) {
        if (r->day == today) snprintf(when, sizeof when, "today");
        else if (r->day == today + 1) snprintf(when, sizeof when, "tomorrow");
        else { char d[64]; cal_format_date_long(r->day, d, sizeof d); snprintf(when, sizeof when, "on %s", d); }
    } else {
        char t[32], ahead[48];
        cal_format_time(r->minute, clock24, t, sizeof t);
        if (left <= 0) snprintf(ahead, sizeof ahead, "now");
        else if (left < 60) snprintf(ahead, sizeof ahead, "in %lld minute%s", left, left == 1 ? "" : "s");
        else if (left < 1440 && left % 60 == 0) snprintf(ahead, sizeof ahead, "in %lld hour%s", left / 60, left == 60 ? "" : "s");
        else if (left < 1440) snprintf(ahead, sizeof ahead, "in %lld hours %lld minutes", left / 60, left % 60);
        else snprintf(ahead, sizeof ahead, r->day == today + 1 ? "tomorrow" : "in %lld days", left / 1440);
        snprintf(when, sizeof when, "%s, %s", t, ahead);
    }
    snprintf(out, size, "%s, %s", r->title, when);
}
