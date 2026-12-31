/* Calendar logic with no Bread SDK dependency, so it can be tested on any host. */
#ifndef BRAILLE_CALENDAR_H
#define BRAILLE_CALENDAR_H
#include <stddef.h>
#include <stdint.h>

#define WEEK_CELLS 20          /* 7 days x 2 cells + 6 separators */
#define TITLE_MAX 160
#define NOTE_MAX 480
#define ALL_DAY (-1)

/* ---- Dates, as days since 1970-01-01 (proleptic Gregorian, no time zone involved). ---- */
typedef struct { int year, month, day; } CivilDate;
long cal_days_from_civil(int year, int month, int day);
CivilDate cal_civil_from_days(long days);
int cal_weekday(long days);                       /* 0 Sunday .. 6 Saturday */
long cal_week_start(long day, int monday_first);  /* first day of the week holding DAY */
int cal_days_in_month(int year, int month);
long cal_today(void);                             /* from the device clock and /etc/localtime */

extern const char *const cal_weekday_names[7];    /* "sunday".. */
extern const char *const cal_month_names[13];     /* [1] "january".. */

/* "12/25", "12/25/2026", "12/25/26", "2026-12-25", "december 25", "dec 25th 2026",
 * "25 december", "today", "tomorrow", "yesterday", "friday", "fri", "next friday".
 * Without a year, a date already past this year means next year. TODAY anchors the words.
 * 0 and *DAYS on success, -1 when not a valid date. */
int cal_parse_date(const char *text, long today, long *days);
/* Also relative: "f2w", "b2y", "+3d", "-1m", "in 3 days", "2 weeks ago", "next month", "last year". */
/* DAY moved by COUNT units: 'd' days, 'w' weeks, 'm' months, 'y' years. A month or year move keeps
 * the day of the month, or the month's last day when it has fewer (Jan 31 + 1 month: Feb 28). */
long cal_move(long day, int count, char unit);
/* Only the relative forms, counted from FROM (such as the selected day): 0 and *DAYS, or -1. */
int cal_parse_relative(const char *text, long from, long *days);
long cal_add_months(long day, int months);
/* "9", "930", "9:30", "9.30", "9:30pm", "9:30 p.m.", "21:30", "noon", "midnight".
 * 0 and *MINUTES (0..1439), 1 for blank (all day), -1 when not understood. */
int cal_parse_time(const char *text, int *minutes);
/* "9:30 am" (clock24 0) or "09:30" (clock24 1); ALL_DAY gives "all day". */
void cal_format_time(int minutes, int clock24, char *out, size_t size);
/* "12/05/2026" */
void cal_format_date_short(long day, char *out, size_t size);
/* "saturday december 5 2026" */
void cal_format_date_long(long day, char *out, size_t size);

/* ---- Appointments. ---- */
typedef struct {
    uint32_t id;               /* stable while the app runs, never 0 */
    long day;
    int minute;                /* 0..1439, or ALL_DAY */
    char title[TITLE_MAX];
    char note[NOTE_MAX];
    uint8_t source;            /* 0: your own; 1..: an outside calendar (read only), not saved */
    /* Repeating (your own): REPEAT is a REPEAT_* kind, from DAY; it ends on UNTIL (0: never) or
     * after COUNT times (0: no limit). EX: days left out (one deleted or changed on its own). */
    uint8_t repeat;
    uint8_t days;              /* REPEAT_WEEKLY_DAYS: the weekdays, bit 0 Sunday .. bit 6 Saturday */
    long until;
    int count;
    uint8_t nex;
    long ex[48];
    uint32_t series;           /* in a list of occurrences: the id of the appointment it is of */
    /* Saved: UID names a repeating appointment for good (ids change each run); FROM is the UID of
     * the series an appointment was changed out of on its own, or 0. */
    uint32_t uid, from;
    /* Reminder: minutes before (0 at the time), REMIND_NONE, or REMIND_DEFAULT (the setting: for
     * a timed appointment the default lead, for an all-day one none). */
    int remind;
} Appointment;

enum { REMIND_DEFAULT = -2, REMIND_NONE = -1 };
#define REMIND_ALL_DAY_MINUTE (9 * 60)   /* an all-day appointment's reminder counts from 9:00 am */

/* A reminder due: AT in local minutes (day * 1440 + minute), for the occurrence on DAY at MINUTE. */
typedef struct {
    long long at;
    long day;
    int minute, lead;
    uint8_t source;
    uint32_t key;              /* the same for the same occurrence on every run */
    char title[TITLE_MAX];
} Reminder;

enum { REPEAT_NEVER, REPEAT_DAILY, REPEAT_WEEKDAYS, REPEAT_WEEKLY, REPEAT_FORTNIGHTLY,
       REPEAT_MONTHLY_DATE, REPEAT_MONTHLY_WEEKDAY, REPEAT_YEARLY, REPEAT_WEEKLY_DAYS, REPEAT_KINDS };
/* "every week", "every month on the 2nd tuesday"... for DAY (the series' first). */
void cal_repeat_text(int repeat, int days, long day, char *out, size_t size);
/* The iCalendar RRULE for a kind from DAY, such as "FREQ=MONTHLY;BYDAY=2TU"; "" for REPEAT_NEVER. */
void cal_repeat_rule(int repeat, int days, long day, char *out, size_t size);
/* Weekday names in TEXT ("tuesday and thursday", "mon wed fri", "tu, th") as a DAYS mask; 0 if none,
 * -1 if a word is neither a weekday nor "and". */
int cal_parse_days(const char *text);

typedef struct {
    Appointment *items;
    size_t count, capacity;
    uint32_t next_id;
} Calendar;

void cal_init(Calendar *);
void cal_free(Calendar *);
/* Reads PATH (a missing file is an empty calendar). 0, or -1 on a read error. Bad lines are skipped. */
int cal_load(Calendar *, const char *path);
/* Writes PATH atomically (temporary file, fsync, rename). 0 or -1. */
int cal_save(const Calendar *, const char *path);
/* Adds and keeps the list sorted; returns the new id, or 0 when out of memory. */
uint32_t cal_add(Calendar *, long day, int minute, const char *title, const char *note);
/* Replaces fields of an existing appointment and re-sorts. 0, or -1 if ID is unknown. */
int cal_update(Calendar *, uint32_t id, long day, int minute, const char *title, const char *note);
int cal_remove(Calendar *, uint32_t id);
/* Sets how an appointment repeats. 0, or -1 if ID is unknown. */
int cal_set_repeat(Calendar *, uint32_t id, int repeat, int days, long until, int count);
/* The minutes before A that its reminder comes, or -1 for none: DEFAULT_LEAD is the setting for
 * timed appointments (-1: none); OUTSIDE_ON is whether outside calendars' appointments remind. */
int cal_reminder_lead(const Appointment *a, int default_lead, int outside_on);
/* The reminders due from FROM (exclusive) to TO (inclusive), local minutes, from VIEW (your own,
 * as occurrences) and EXT (outside calendars, may be NULL), in time order: up to MAX in OUT;
 * returns how many there are. */
size_t cal_reminders_between(const Calendar *view, const Calendar *ext, long long from, long long to,
                             int default_lead, int outside_on, Reminder *out, size_t max);
/* "Dentist, 3:00 pm, in 15 minutes", "Board meeting, now", "Holiday, tomorrow" */
void cal_reminder_text(const Reminder *r, long long now, int clock24, char *out, size_t size);
/* A UID for a new series, unused in CAL. */
uint32_t cal_new_uid(const Calendar *);
/* How many of CAL's appointments were changed out of the series with UID on their own. */
size_t cal_count_from(const Calendar *, uint32_t uid);
/* Removes those, returning how many. */
size_t cal_remove_from(Calendar *, uint32_t uid);
/* Leaves DAY out of a repeating appointment. 0, or -1 (unknown, or too many left out). */
int cal_add_exdate(Calendar *, uint32_t id, long day);
/* Adds without sorting, for many at once (cal_sort after). The new id, or 0. */
uint32_t cal_append(Calendar *, long day, int minute, const char *title, const char *note, uint8_t source);
void cal_sort(Calendar *);
/* Empties the list, keeping its memory. */
void cal_clear(Calendar *);
Appointment *cal_find(Calendar *, uint32_t id);
size_t cal_count_on(const Calendar *, long day);
/* Fills OUT with up to MAX pointers to DAY's appointments in time order (all-day first);
 * returns the total number on that day. */
size_t cal_list_day(Calendar *, long day, Appointment **out, size_t max);

/* ---- The 20-cell week line. ---- */
/* TEXT gets WEEK_CELLS characters + NUL: "29 30  1  2  3  4  5" (dates) or
 * "su mo tu we th fr sa" (names). DOTS gets WEEK_CELLS bytes to add on top:
 * dot 7 (0x40) under a day with appointments, dot 8 (0x80) under today. */
/* EXTRA (may be NULL): outside calendars, counted with CAL. */
void cal_week_line(const Calendar *, const Calendar *extra, long week_start, long today, int show_names,
                   char text[WEEK_CELLS + 1], uint8_t dots[WEEK_CELLS]);
/* The day a routing key on display cell CELL means, 0..6, or -1 past the week. */
int cal_route_to_day(unsigned cell);
/* Speech for the week line: dates covered and which days have appointments. */
void cal_week_speech(const Calendar *, const Calendar *extra, long week_start, long today, char *out, size_t size);

#endif
