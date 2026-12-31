#define _DEFAULT_SOURCE   /* not _GNU_SOURCE: it binds sscanf/strtol to glibc 2.38 symbols the reader lacks */
#include "ics.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define MAX_ITER 200000L     /* days looked at per series: from 1970 to 2040 is about 25000 */
#define MAX_SPAN 31          /* days an all-day event is shown on */

typedef struct { long day; int min; int has_time, utc; char tzid[64]; } Dt;

typedef struct {
    char freq;                       /* 'D', 'W', 'M', 'Y', or 0 for none */
    int interval, count, wkst;       /* wkst: 0 Sunday .. 6 Saturday */
    int has_until; Dt until;
    int nbyday; struct { int nth, wday; } byday[16];
    int nbymonthday; int bymonthday[31];
    int nbymonth; int bymonth[12];
} Rule;

typedef struct {
    char uid[160], title[TITLE_MAX], location[160];
    Dt start, end; int has_start, has_end;
    Rule rule;
    Dt *ex; size_t nex, capex;
    Dt rid; int has_rid;
    int cancelled;
} Event;

typedef struct { long onset_day; int onset_min, yearly, month, nth, wday, offset; } ZonePart;
typedef struct { char tzid[64]; int n; ZonePart part[8]; } Zone;

typedef struct {
    Event *ev; size_t nev, capev;
    Zone *zone; size_t nzone, capzone;
} Ics;

static const char *const wday_codes[7] = {"SU", "MO", "TU", "WE", "TH", "FR", "SA"};

/* ---------------------------------------------------------------- small parsers */

static int wday_of(const char *s) {
    for (int i = 0; i < 7; i++) if (!strncmp(s, wday_codes[i], 2)) return i;
    return -1;
}

/* "20261214", "20261214T090000", "20261214T090000Z". 0 or -1. */
static int parse_dt(const char *v, const char *tzid, int is_date, Dt *out) {
    memset(out, 0, sizeof *out);
    int y, m, d, hh = 0, mm = 0, ss = 0;
    if (strlen(v) < 8) return -1;
    for (int i = 0; i < 8; i++) if (!isdigit((unsigned char)v[i])) return -1;
    y = (v[0] - '0') * 1000 + (v[1] - '0') * 100 + (v[2] - '0') * 10 + (v[3] - '0');
    m = (v[4] - '0') * 10 + (v[5] - '0');
    d = (v[6] - '0') * 10 + (v[7] - '0');
    if (m < 1 || m > 12 || d < 1 || d > cal_days_in_month(y, m)) return -1;
    out->day = cal_days_from_civil(y, m, d);
    if (v[8] == 'T' && !is_date) {
        for (int i = 9; i < 15; i++) if (!isdigit((unsigned char)v[i])) return -1;
        hh = (v[9] - '0') * 10 + (v[10] - '0');
        mm = (v[11] - '0') * 10 + (v[12] - '0');
        ss = (v[13] - '0') * 10 + (v[14] - '0');
        (void)ss;
        if (hh > 23 || mm > 59) return -1;
        out->has_time = 1;
        out->min = hh * 60 + mm;
        out->utc = v[15] == 'Z';
        if (!out->utc && tzid) snprintf(out->tzid, sizeof out->tzid, "%s", tzid);
    }
    return 0;
}

/* "+0200", "-0530": minutes. */
static int parse_offset(const char *v) {
    int sign = v[0] == '-' ? -1 : 1;
    if (v[0] == '+' || v[0] == '-') v++;
    if (strlen(v) < 4) return 0;
    return sign * (((v[0] - '0') * 10 + (v[1] - '0')) * 60 + (v[2] - '0') * 10 + (v[3] - '0'));
}

static void parse_rule(const char *v, Rule *r) {
    memset(r, 0, sizeof *r);
    r->interval = 1;
    r->wkst = 1;   /* Monday, the RFC 5545 default */
    char buf[512];
    snprintf(buf, sizeof buf, "%s", v);
    for (char *part = strtok(buf, ";"); part; part = strtok(NULL, ";")) {
        char *eq = strchr(part, '=');
        if (!eq) continue;
        *eq = 0;
        const char *key = part, *val = eq + 1;
        if (!strcmp(key, "FREQ")) {
            r->freq = !strcmp(val, "DAILY") ? 'D' : !strcmp(val, "WEEKLY") ? 'W' :
                      !strcmp(val, "MONTHLY") ? 'M' : !strcmp(val, "YEARLY") ? 'Y' : '?';
        } else if (!strcmp(key, "INTERVAL")) {
            r->interval = atoi(val) > 0 ? atoi(val) : 1;
        } else if (!strcmp(key, "COUNT")) {
            r->count = atoi(val);
        } else if (!strcmp(key, "UNTIL")) {
            r->has_until = parse_dt(val, NULL, strlen(val) == 8, &r->until) == 0;
        } else if (!strcmp(key, "WKST")) {
            int w = wday_of(val);
            if (w >= 0) r->wkst = w;
        } else if (!strcmp(key, "BYDAY") || !strcmp(key, "BYMONTHDAY") || !strcmp(key, "BYMONTH")) {
            const char *p = val;
            while (*p) {
                char item[16];
                size_t n = 0;
                while (*p && *p != ',' && n + 1 < sizeof item) item[n++] = *p++;
                item[n] = 0;
                if (*p == ',') p++;
                if (!strcmp(key, "BYDAY") && r->nbyday < 16) {
                    char *q = item;
                    int nth = (int)strtol(q, &q, 10);
                    int w = wday_of(q);
                    if (w >= 0) { r->byday[r->nbyday].nth = nth; r->byday[r->nbyday++].wday = w; }
                } else if (!strcmp(key, "BYMONTHDAY") && r->nbymonthday < 31) {
                    int d = atoi(item);
                    if (d) r->bymonthday[r->nbymonthday++] = d;
                } else if (!strcmp(key, "BYMONTH") && r->nbymonth < 12) {
                    int m = atoi(item);
                    if (m >= 1 && m <= 12) r->bymonth[r->nbymonth++] = m;
                }
            }
        }
    }
}

/* Unescapes TEXT values in place: \n and \N become a space, \, \; \\ their character. */
static void unescape(char *s) {
    char *o = s;
    for (char *p = s; *p; p++) {
        if (*p == '\\' && p[1]) {
            p++;
            *o++ = (*p == 'n' || *p == 'N') ? ' ' : *p;
        } else {
            *o++ = *p;
        }
    }
    *o = 0;
}

/* ---------------------------------------------------------------- time zones */

static const Zone *find_zone(const Ics *ics, const char *tzid) {
    for (size_t i = 0; i < ics->nzone; i++)
        if (!strcmp(ics->zone[i].tzid, tzid)) return &ics->zone[i];
    return NULL;
}

/* The day of the NTH WDAY of month M in year Y (NTH -1 is the last). */
static long nth_wday(int y, int m, int nth, int wday) {
    if (nth > 0) {
        long first = cal_days_from_civil(y, m, 1);
        return first + (wday - cal_weekday(first) + 7) % 7 + 7L * (nth - 1);
    }
    long last = cal_days_from_civil(y, m, cal_days_in_month(y, m));
    return last - (cal_weekday(last) - wday + 7) % 7 + 7L * (nth + 1);
}

/* The zone's UTC offset in minutes at wall time DAY, MIN: the part whose latest onset came last. */
static int zone_offset(const Zone *z, long day, int min) {
    long long at = (long long)day * 1440 + min, best = -1;
    int off = z->n ? z->part[0].offset : 0;
    int year = cal_civil_from_days(day).year;
    for (int i = 0; i < z->n; i++) {
        const ZonePart *p = &z->part[i];
        for (int y = year - 1; y <= year; y++) {
            long onset = p->yearly ? nth_wday(y, p->month, p->nth, p->wday) : p->onset_day;
            long long stamp = (long long)onset * 1440 + p->onset_min;
            if (stamp <= at && stamp > best) { best = stamp; off = p->offset; }
            if (!p->yearly) break;
        }
    }
    return off;
}

static void epoch_to_local(long long epoch, long *day, int *min) {
    time_t t = (time_t)epoch;
    struct tm tm;
    if (!localtime_r(&t, &tm)) { *day = (long)(epoch / 86400); *min = (int)(epoch % 86400 / 60); return; }
    *day = cal_days_from_civil(tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
    *min = tm.tm_hour * 60 + tm.tm_min;
}

/* A date-time as local DAY and MIN (ALL_DAY for a date). */
static void to_local(const Ics *ics, const Dt *t, long *day, int *min) {
    if (!t->has_time) { *day = t->day; *min = ALL_DAY; return; }
    long long wall = (long long)t->day * 86400 + t->min * 60;
    if (t->utc) { epoch_to_local(wall, day, min); return; }
    const Zone *z = t->tzid[0] ? find_zone(ics, t->tzid) : NULL;
    if (z) { epoch_to_local(wall - zone_offset(z, t->day, t->min) * 60LL, day, min); return; }
    *day = t->day;        /* floating, or a zone the file doesn't describe: as written */
    *min = t->min;
}

/* ---------------------------------------------------------------- reading the file */

static int add_event(Ics *ics) {
    if (ics->nev == ics->capev) {
        size_t cap = ics->capev ? ics->capev * 2 : 64;
        Event *e = realloc(ics->ev, cap * sizeof *e);
        if (!e) return -1;
        ics->ev = e;
        ics->capev = cap;
    }
    memset(&ics->ev[ics->nev++], 0, sizeof *ics->ev);
    return 0;
}

static int add_zone(Ics *ics) {
    if (ics->nzone == ics->capzone) {
        size_t cap = ics->capzone ? ics->capzone * 2 : 8;
        Zone *z = realloc(ics->zone, cap * sizeof *z);
        if (!z) return -1;
        ics->zone = z;
        ics->capzone = cap;
    }
    memset(&ics->zone[ics->nzone++], 0, sizeof *ics->zone);
    return 0;
}

static void add_exdate(Event *e, const Dt *t) {
    if (e->nex == e->capex) {
        size_t cap = e->capex ? e->capex * 2 : 8;
        Dt *x = realloc(e->ex, cap * sizeof *x);
        if (!x) return;
        e->ex = x;
        e->capex = cap;
    }
    e->ex[e->nex++] = *t;
}

/* Splits "NAME;P1=a;P2="b":VALUE" (in place): NAME, the TZID and VALUE parameters, and the value. */
static char *split_property(char *line, char **tzid, int *is_date) {
    *tzid = NULL;
    *is_date = 0;
    char *p = line;
    int quoted = 0;
    while (*p && (quoted || *p != ':')) { if (*p == '"') quoted = !quoted; p++; }
    if (!*p) return NULL;
    *p = 0;
    char *value = p + 1;
    char *semi = strchr(line, ';');
    if (semi) {
        *semi = 0;
        for (char *param = semi + 1; param && *param;) {
            char *next = param;
            int q = 0;
            while (*next && (q || *next != ';')) { if (*next == '"') q = !q; next++; }
            if (*next) *next++ = 0; else next = NULL;
            if (!strncmp(param, "TZID=", 5)) {
                char *t = param + 5;
                if (*t == '"') { t++; char *end = strchr(t, '"'); if (end) *end = 0; }
                *tzid = t;
            } else if (!strcmp(param, "VALUE=DATE")) {
                *is_date = 1;
            }
            param = next;
        }
    }
    return value;
}

static int parse_ics(Ics *ics, const char *text, size_t len) {
    /* Unfold: a line starting with a space or tab continues the one before. */
    char *buf = malloc(len + 1);
    if (!buf) return -1;
    size_t n = 0;
    for (size_t i = 0; i < len; i++) {
        if (text[i] == '\r') continue;
        if (text[i] == '\n' && i + 1 < len && (text[i + 1] == ' ' || text[i + 1] == '\t')) { i++; continue; }
        buf[n++] = text[i];
    }
    buf[n] = 0;
    int in_event = 0, in_zone = 0, in_part = 0, seen_calendar = 0;
    for (char *line = buf, *next; line; line = next) {
        next = strchr(line, '\n');
        if (next) *next++ = 0;
        if (!strcmp(line, "BEGIN:VCALENDAR")) { seen_calendar = 1; continue; }
        if (!strcmp(line, "BEGIN:VEVENT")) { if (add_event(ics) == 0) in_event = 1; continue; }
        if (!strcmp(line, "END:VEVENT")) { in_event = 0; continue; }
        if (!strcmp(line, "BEGIN:VTIMEZONE")) { if (add_zone(ics) == 0) in_zone = 1; continue; }
        if (!strcmp(line, "END:VTIMEZONE")) { in_zone = 0; continue; }
        if (in_zone && (!strcmp(line, "BEGIN:STANDARD") || !strcmp(line, "BEGIN:DAYLIGHT"))) {
            Zone *z = &ics->zone[ics->nzone - 1];
            if (z->n < 8) { memset(&z->part[z->n], 0, sizeof *z->part); z->n++; in_part = 1; }
            continue;
        }
        if (in_zone && (!strcmp(line, "END:STANDARD") || !strcmp(line, "END:DAYLIGHT"))) { in_part = 0; continue; }
        if (!in_event && !in_zone) continue;
        char *tzid;
        int is_date;
        char *value = split_property(line, &tzid, &is_date);
        if (!value) continue;
        if (in_zone) {
            Zone *z = &ics->zone[ics->nzone - 1];
            if (!strcmp(line, "TZID")) snprintf(z->tzid, sizeof z->tzid, "%s", value);
            if (!in_part || !z->n) continue;
            ZonePart *p = &z->part[z->n - 1];
            if (!strcmp(line, "TZOFFSETTO")) p->offset = parse_offset(value);
            else if (!strcmp(line, "DTSTART")) {
                Dt t;
                if (parse_dt(value, NULL, 0, &t) == 0) { p->onset_day = t.day; p->onset_min = t.min; }
            } else if (!strcmp(line, "RRULE")) {
                Rule r;
                parse_rule(value, &r);
                if (r.freq == 'Y' && r.nbymonth && r.nbyday) {
                    p->yearly = 1;
                    p->month = r.bymonth[0];
                    p->nth = r.byday[0].nth ? r.byday[0].nth : 1;
                    p->wday = r.byday[0].wday;
                }
            }
            continue;
        }
        Event *e = &ics->ev[ics->nev - 1];
        if (!strcmp(line, "UID")) snprintf(e->uid, sizeof e->uid, "%s", value);
        else if (!strcmp(line, "SUMMARY")) { snprintf(e->title, sizeof e->title, "%s", value); unescape(e->title); }
        else if (!strcmp(line, "LOCATION")) { snprintf(e->location, sizeof e->location, "%s", value); unescape(e->location); }
        else if (!strcmp(line, "STATUS")) e->cancelled = !strcmp(value, "CANCELLED");
        else if (!strcmp(line, "DTSTART")) e->has_start = parse_dt(value, tzid, is_date, &e->start) == 0;
        else if (!strcmp(line, "DTEND")) e->has_end = parse_dt(value, tzid, is_date, &e->end) == 0;
        else if (!strcmp(line, "RRULE")) parse_rule(value, &e->rule);
        else if (!strcmp(line, "RECURRENCE-ID")) e->has_rid = parse_dt(value, tzid, is_date, &e->rid) == 0;
        else if (!strcmp(line, "EXDATE")) {
            for (char *v = strtok(value, ","); v; v = strtok(NULL, ",")) {
                Dt t;
                if (parse_dt(v, tzid, is_date, &t) == 0) add_exdate(e, &t);
            }
        }
    }
    free(buf);
    return seen_calendar ? 0 : -1;
}

/* ---------------------------------------------------------------- repeating events */

static int in_list(const int *list, int n, int v) {
    for (int i = 0; i < n; i++) if (list[i] == v) return 1;
    return 0;
}

/* Whether day D of its month matches the rule's BYMONTHDAY or BYDAY, or else START_DOM. */
static int month_day_matches(const Rule *r, long d, CivilDate c, int start_dom) {
    int dim = cal_days_in_month(c.year, c.month);
    if (r->nbymonthday) {
        for (int i = 0; i < r->nbymonthday; i++) {
            int v = r->bymonthday[i];
            if (v > 0 ? c.day == v : c.day == dim + v + 1) return 1;
        }
        return 0;
    }
    if (r->nbyday) {
        int wd = cal_weekday(d), from_start = (c.day - 1) / 7 + 1, from_end = -((dim - c.day) / 7 + 1);
        for (int i = 0; i < r->nbyday; i++)
            if (r->byday[i].wday == wd &&
                (r->byday[i].nth == 0 || r->byday[i].nth == from_start || r->byday[i].nth == from_end))
                return 1;
        return 0;
    }
    return c.day == start_dom;
}

static long week_of(long day, int wkst) {
    return day - (cal_weekday(day) - wkst + 7) % 7;
}

static int rule_matches(const Rule *r, long start, long d) {
    CivilDate cs = cal_civil_from_days(start), cd = cal_civil_from_days(d);
    switch (r->freq) {
    case 'D':
        if ((d - start) % r->interval) return 0;
        if (r->nbymonth && !in_list(r->bymonth, r->nbymonth, cd.month)) return 0;
        if (r->nbyday) {
            int wd = cal_weekday(d), ok = 0;
            for (int i = 0; i < r->nbyday; i++) ok |= r->byday[i].wday == wd;
            if (!ok) return 0;
        }
        return 1;
    case 'W': {
        long weeks = (week_of(d, r->wkst) - week_of(start, r->wkst)) / 7;
        if (weeks % r->interval) return 0;
        if (r->nbymonth && !in_list(r->bymonth, r->nbymonth, cd.month)) return 0;
        int wd = cal_weekday(d);
        if (!r->nbyday) return wd == cal_weekday(start);
        for (int i = 0; i < r->nbyday; i++) if (r->byday[i].wday == wd) return 1;
        return 0;
    }
    case 'M': {
        long months = (long)(cd.year - cs.year) * 12 + (cd.month - cs.month);
        if (months % r->interval) return 0;
        if (r->nbymonth && !in_list(r->bymonth, r->nbymonth, cd.month)) return 0;
        return month_day_matches(r, d, cd, cs.day);
    }
    case 'Y':
        if ((cd.year - cs.year) % r->interval) return 0;
        if (r->nbymonth ? !in_list(r->bymonth, r->nbymonth, cd.month) : cd.month != cs.month) return 0;
        return month_day_matches(r, d, cd, cs.day);
    default:
        return 0;
    }
}

/* ---------------------------------------------------------------- output */

typedef struct { Calendar *cal; uint8_t source; long from, to; int added; } Out;

static void emit(Out *o, const Ics *ics, const Event *e, const Dt *at) {
    long day;
    int min;
    to_local(ics, at, &day, &min);
    int span = 1;
    if (min == ALL_DAY && e->has_end && !e->end.has_time && e->end.day > e->start.day)
        span = (int)(e->end.day - e->start.day);
    if (span > MAX_SPAN) span = MAX_SPAN;
    char note[NOTE_MAX] = "";
    if (e->location[0]) snprintf(note, sizeof note, "Location: %s", e->location);
    for (int i = 0; i < span; i++) {
        if (day + i < o->from || day + i > o->to) continue;
        if (cal_append(o->cal, day + i, min, e->title[0] ? e->title : "Untitled", note, o->source))
            o->added++;
    }
}

/* Whether the occurrence at wall time AT is excluded by E's EXDATEs, or replaced by an override. */
static int excluded(const Ics *ics, const Event *e, const Dt *at) {
    long day;
    int min;
    to_local(ics, at, &day, &min);
    for (size_t i = 0; i < e->nex; i++) {
        long xd;
        int xm;
        to_local(ics, &e->ex[i], &xd, &xm);
        if (xd == day && (xm == min || xm == ALL_DAY || min == ALL_DAY)) return 1;
    }
    for (size_t i = 0; i < ics->nev; i++) {
        const Event *o = &ics->ev[i];
        if (!o->has_rid || strcmp(o->uid, e->uid)) continue;
        long rd;
        int rm;
        to_local(ics, &o->rid, &rd, &rm);
        if (rd == day && (rm == min || rm == ALL_DAY || min == ALL_DAY)) return 1;
    }
    return 0;
}

int ics_expand(const Calendar *own, Calendar *out, long from, long to) {
    int added = 0;
    for (size_t i = 0; i < own->count; i++) {
        const Appointment *a = &own->items[i];
        if (!a->repeat) {
            if (a->day >= from && a->day <= to && cal_append(out, a->day, a->minute, a->title, a->note, 0)) {
                out->items[out->count - 1].series = a->id;
                out->items[out->count - 1].remind = a->remind;
                added++;
            }
            continue;
        }
        char text[64];
        Rule r;
        cal_repeat_rule(a->repeat, a->days, a->day, text, sizeof text);
        parse_rule(text, &r);
        /* "Every weekday" from a Saturday starts on the Monday; the other kinds start on DAY. */
        int start_counts = rule_matches(&r, a->day, a->day) ||
                           (a->repeat != REPEAT_WEEKDAYS && a->repeat != REPEAT_WEEKLY_DAYS);
        int count = 0;
        long d = a->day;
        for (long iter = 0; iter < MAX_ITER && d <= to; iter++, d++) {
            if (a->until && d > a->until) break;
            if (d == a->day ? !start_counts : !rule_matches(&r, a->day, d)) continue;
            if (a->count && ++count > a->count) break;
            if (d < from) continue;
            int left_out = 0;
            for (int k = 0; k < a->nex; k++) left_out |= a->ex[k] == d;
            if (left_out) continue;
            if (cal_append(out, d, a->minute, a->title, a->note, 0)) {
                Appointment *o = &out->items[out->count - 1];
                o->series = a->id;
                o->repeat = a->repeat;
                o->remind = a->remind;
                added++;
            }
        }
    }
    return added;
}

int ics_load(Calendar *cal, const char *text, size_t len, uint8_t source, long from, long to) {
    Ics ics;
    memset(&ics, 0, sizeof ics);
    if (parse_ics(&ics, text, len) < 0) { free(ics.ev); free(ics.zone); return -1; }
    Out o = {cal, source, from, to, 0};
    for (size_t i = 0; i < ics.nev; i++) {
        const Event *e = &ics.ev[i];
        if (!e->has_start || e->cancelled) continue;
        if (e->has_rid || !e->rule.freq || e->rule.freq == '?') {
            emit(&o, &ics, e, &e->start);   /* a single event, or one moved occurrence of a series */
            continue;
        }
        long until_day = 0;
        int until_min = 0;
        if (e->rule.has_until) to_local(&ics, &e->rule.until, &until_day, &until_min);
        int count = 0;
        long d = e->start.day;
        for (long iter = 0; iter < MAX_ITER; iter++, d++) {
            if (d > to + 1) break;
            if (d != e->start.day && !rule_matches(&e->rule, e->start.day, d)) continue;
            Dt at = e->start;
            at.day = d;
            if (e->rule.has_until) {
                long ld;
                int lm;
                to_local(&ics, &at, &ld, &lm);
                if (ld > until_day || (ld == until_day && lm != ALL_DAY && until_min != ALL_DAY && lm > until_min))
                    break;
            }
            if (e->rule.count && ++count > e->rule.count) break;
            if (d + MAX_SPAN < from) continue;
            if (!excluded(&ics, e, &at)) emit(&o, &ics, e, &at);
        }
    }
    for (size_t i = 0; i < ics.nev; i++) free(ics.ev[i].ex);
    free(ics.ev);
    free(ics.zone);
    return o.added;
}
