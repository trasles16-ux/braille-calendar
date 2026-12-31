/* Host tests for ics.c: cc -Isource tests/test_ics.c source/ics.c source/calendar.c && ./a.out
 * Runs in Africa/Johannesburg time (UTC+2, no daylight saving), as the user's display does. */
#include "ics.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static long D(int y, int m, int d) { return cal_days_from_civil(y, m, d); }

/* How many occurrences titled TITLE are on DAY at MINUTE (-2: any time). */
static int has(const Calendar *c, long day, int minute, const char *title) {
    int n = 0;
    for (size_t i = 0; i < c->count; i++)
        if (c->items[i].day == day && (minute == -2 || c->items[i].minute == minute) &&
            !strcmp(c->items[i].title, title))
            n++;
    return n;
}

static int total(const Calendar *c, const char *title) {
    int n = 0;
    for (size_t i = 0; i < c->count; i++) n += !strcmp(c->items[i].title, title);
    return n;
}

static const char ics[] =
    "BEGIN:VCALENDAR\r\n"
    "VERSION:2.0\r\n"
    /* Outlook names zones by Windows names, with a fixed offset for South Africa. */
    "BEGIN:VTIMEZONE\r\nTZID:South Africa Standard Time\r\n"
    "BEGIN:STANDARD\r\nDTSTART:16010101T000000\r\nTZOFFSETFROM:+0200\r\nTZOFFSETTO:+0200\r\nEND:STANDARD\r\n"
    "END:VTIMEZONE\r\n"
    /* A zone with daylight saving, to check the rules. */
    "BEGIN:VTIMEZONE\r\nTZID:America/New_York\r\n"
    "BEGIN:DAYLIGHT\r\nTZOFFSETFROM:-0500\r\nTZOFFSETTO:-0400\r\nDTSTART:19700308T020000\r\n"
    "RRULE:FREQ=YEARLY;BYMONTH=3;BYDAY=2SU\r\nEND:DAYLIGHT\r\n"
    "BEGIN:STANDARD\r\nTZOFFSETFROM:-0400\r\nTZOFFSETTO:-0500\r\nDTSTART:19701101T020000\r\n"
    "RRULE:FREQ=YEARLY;BYMONTH=11;BYDAY=1SU\r\nEND:STANDARD\r\n"
    "END:VTIMEZONE\r\n"
    "BEGIN:VEVENT\r\nUID:a\r\nSUMMARY:Outlook zone\r\n"
    "DTSTART;TZID=South Africa Standard Time:20261214T090000\r\nEND:VEVENT\r\n"
    "BEGIN:VEVENT\r\nUID:b\r\nSUMMARY:UTC time\r\nDTSTART:20261214T070000Z\r\nEND:VEVENT\r\n"
    "BEGIN:VEVENT\r\nUID:c\r\nSUMMARY:Holiday\r\n"
    "DTSTART;VALUE=DATE:20261224\r\nDTEND;VALUE=DATE:20261227\r\nEND:VEVENT\r\n"
    "BEGIN:VEVENT\r\nUID:d\r\nSUMMARY:Gym\r\nDTSTART;TZID=South Africa Standard Time:20261201T060000\r\n"
    "RRULE:FREQ=WEEKLY;BYDAY=TU,TH;COUNT=4\r\nEND:VEVENT\r\n"
    "BEGIN:VEVENT\r\nUID:e\r\nSUMMARY:Board\r\nDTSTART;TZID=South Africa Standard Time:20261208T100000\r\n"
    "RRULE:FREQ=MONTHLY;BYDAY=2TU\r\nEND:VEVENT\r\n"
    "BEGIN:VEVENT\r\nUID:f\r\nSUMMARY:Birthday\r\nDTSTART;VALUE=DATE:19700315\r\n"
    "RRULE:FREQ=YEARLY\r\nEND:VEVENT\r\n"
    /* A weekly series with one occurrence deleted and one moved. */
    "BEGIN:VEVENT\r\nUID:g\r\nSUMMARY:Team\r\nDTSTART;TZID=South Africa Standard Time:20261207T080000\r\n"
    "RRULE:FREQ=WEEKLY\r\nEXDATE;TZID=South Africa Standard Time:20261214T080000\r\nEND:VEVENT\r\n"
    "BEGIN:VEVENT\r\nUID:g\r\nSUMMARY:Team\r\nRECURRENCE-ID;TZID=South Africa Standard Time:20261221T080000\r\n"
    "DTSTART;TZID=South Africa Standard Time:20261222T100000\r\nEND:VEVENT\r\n"
    "BEGIN:VEVENT\r\nUID:h\r\nSUMMARY:Course\r\nDTSTART:20261201T070000Z\r\n"
    "RRULE:FREQ=DAILY;UNTIL=20261203T235959Z\r\nEND:VEVENT\r\n"
    "BEGIN:VEVENT\r\nUID:i\r\nSUMMARY:NY summer\r\nDTSTART;TZID=America/New_York:20260701T090000\r\nEND:VEVENT\r\n"
    "BEGIN:VEVENT\r\nUID:j\r\nSUMMARY:NY winter\r\nDTSTART;TZID=America/New_York:20261201T090000\r\nEND:VEVENT\r\n"
    /* A folded line and escaped characters. */
    "BEGIN:VEVENT\r\nUID:k\r\nSUMMARY:Lunch\\, with \r\n Kev\r\nLOCATION:Cafe\\; upstairs\r\n"
    "DTSTART;TZID=\"South Africa Standard Time\":20261215T123000\r\nEND:VEVENT\r\n"
    "BEGIN:VEVENT\r\nUID:l\r\nSUMMARY:Cancelled\r\nSTATUS:CANCELLED\r\nDTSTART:20261215T080000Z\r\nEND:VEVENT\r\n"
    "BEGIN:VEVENT\r\nUID:m\r\nSUMMARY:Fortnightly\r\nDTSTART;VALUE=DATE:20261202\r\n"
    "RRULE:FREQ=WEEKLY;INTERVAL=2;BYDAY=WE;WKST=SU\r\nEND:VEVENT\r\n"
    "BEGIN:VEVENT\r\nUID:n\r\nSUMMARY:Month end\r\nDTSTART;VALUE=DATE:20261231\r\n"
    "RRULE:FREQ=MONTHLY;BYMONTHDAY=-1;COUNT=3\r\nEND:VEVENT\r\n"
    "END:VCALENDAR\r\n";

int main(void) {
    setenv("TZ", "Africa/Johannesburg", 1);
    tzset();
    Calendar c;
    cal_init(&c);
    int n = ics_load(&c, ics, sizeof ics - 1, 3, D(2026, 6, 1), D(2027, 3, 31));
    cal_sort(&c);
    CHECK(n > 0);
    for (size_t i = 0; i < c.count; i++) CHECK(c.items[i].source == 3);

    CHECK(has(&c, D(2026, 12, 14), 9 * 60, "Outlook zone") == 1);
    CHECK(has(&c, D(2026, 12, 14), 9 * 60, "UTC time") == 1);
    CHECK(has(&c, D(2026, 12, 24), ALL_DAY, "Holiday") && has(&c, D(2026, 12, 25), ALL_DAY, "Holiday") &&
          has(&c, D(2026, 12, 26), ALL_DAY, "Holiday") && !has(&c, D(2026, 12, 27), -2, "Holiday"));
    CHECK(total(&c, "Gym") == 4);
    CHECK(has(&c, D(2026, 12, 1), 360, "Gym") && has(&c, D(2026, 12, 3), 360, "Gym") &&
          has(&c, D(2026, 12, 8), 360, "Gym") && has(&c, D(2026, 12, 10), 360, "Gym"));
    CHECK(total(&c, "Board") == 4);
    CHECK(has(&c, D(2026, 12, 8), 600, "Board") && has(&c, D(2027, 1, 12), 600, "Board") &&
          has(&c, D(2027, 2, 9), 600, "Board") && has(&c, D(2027, 3, 9), 600, "Board"));
    CHECK(has(&c, D(2027, 3, 15), ALL_DAY, "Birthday") == 1 && total(&c, "Birthday") == 1);
    CHECK(has(&c, D(2026, 12, 7), 480, "Team") && has(&c, D(2026, 12, 28), 480, "Team"));
    CHECK(!has(&c, D(2026, 12, 14), -2, "Team"));                         /* deleted */
    CHECK(!has(&c, D(2026, 12, 21), -2, "Team") && has(&c, D(2026, 12, 22), 600, "Team")); /* moved */
    CHECK(total(&c, "Course") == 3 && has(&c, D(2026, 12, 3), 540, "Course"));
    CHECK(has(&c, D(2026, 7, 1), 15 * 60, "NY summer"));                   /* 09:00 EDT = 15:00 SAST */
    CHECK(has(&c, D(2026, 12, 1), 16 * 60, "NY winter"));                  /* 09:00 EST = 16:00 SAST */
    CHECK(has(&c, D(2026, 12, 15), 750, "Lunch, with Kev"));
    for (size_t i = 0; i < c.count; i++)
        if (!strcmp(c.items[i].title, "Lunch, with Kev")) CHECK(!strcmp(c.items[i].note, "Location: Cafe; upstairs"));
    CHECK(total(&c, "Cancelled") == 0);
    CHECK(has(&c, D(2026, 12, 2), ALL_DAY, "Fortnightly") && !has(&c, D(2026, 12, 9), -2, "Fortnightly") &&
          has(&c, D(2026, 12, 16), ALL_DAY, "Fortnightly"));
    CHECK(total(&c, "Month end") == 3 && has(&c, D(2027, 1, 31), ALL_DAY, "Month end") &&
          has(&c, D(2027, 2, 28), ALL_DAY, "Month end"));

    /* The window: nothing outside it. */
    for (size_t i = 0; i < c.count; i++) CHECK(c.items[i].day >= D(2026, 6, 1) && c.items[i].day <= D(2027, 3, 31));

    /* Not a calendar. */
    Calendar bad;
    cal_init(&bad);
    CHECK(ics_load(&bad, "<html>Not found</html>", 22, 1, 0, 100000) == -1 && bad.count == 0);

    /* Your own repeating appointments. */
    {
        Calendar own, v;
        cal_init(&own);
        cal_init(&v);
        uint32_t w = cal_add(&own, D(2026, 12, 1), 540, "Weekly", "");
        cal_set_repeat(&own, w, REPEAT_WEEKLY, 0, 0, 3);
        uint32_t wd = cal_add(&own, D(2026, 12, 5), 480, "Weekdays", "");   /* a Saturday */
        cal_set_repeat(&own, wd, REPEAT_WEEKDAYS, 0, D(2026, 12, 11), 0);
        uint32_t f = cal_add(&own, D(2026, 12, 2), ALL_DAY, "Fortnight", "");
        cal_set_repeat(&own, f, REPEAT_FORTNIGHTLY, 0, D(2026, 12, 31), 0);
        uint32_t md = cal_add(&own, D(2027, 1, 31), 600, "Month end", "");
        cal_set_repeat(&own, md, REPEAT_MONTHLY_DATE, 0, D(2027, 4, 30), 0);
        uint32_t mw = cal_add(&own, D(2026, 12, 8), 600, "Second Tuesday", "");
        cal_set_repeat(&own, mw, REPEAT_MONTHLY_WEEKDAY, 0, D(2027, 2, 28), 0);
        uint32_t lt = cal_add(&own, D(2026, 12, 29), 600, "Last Tuesday", "");
        cal_set_repeat(&own, lt, REPEAT_MONTHLY_WEEKDAY, 0, 0, 3);
        uint32_t y = cal_add(&own, D(2026, 3, 15), ALL_DAY, "Yearly", "");
        cal_set_repeat(&own, y, REPEAT_YEARLY, 0, 0, 0);
        uint32_t x = cal_add(&own, D(2026, 12, 1), 900, "Skipped", "");
        cal_set_repeat(&own, x, REPEAT_WEEKLY, 0, 0, 3);
        cal_add_exdate(&own, x, D(2026, 12, 8));
        uint32_t once = cal_add(&own, D(2026, 12, 20), 700, "Once", "");
        ics_expand(&own, &v, D(2026, 1, 1), D(2027, 12, 31));
        cal_sort(&v);
        CHECK(total(&v, "Weekly") == 3 && has(&v, D(2026, 12, 15), 540, "Weekly"));
        CHECK(total(&v, "Weekdays") == 5 && !has(&v, D(2026, 12, 5), -2, "Weekdays") &&
              has(&v, D(2026, 12, 7), 480, "Weekdays") && has(&v, D(2026, 12, 11), 480, "Weekdays"));
        CHECK(total(&v, "Fortnight") == 3 && has(&v, D(2026, 12, 16), ALL_DAY, "Fortnight") &&
              has(&v, D(2026, 12, 30), ALL_DAY, "Fortnight"));
        CHECK(total(&v, "Month end") == 2 && has(&v, D(2027, 3, 31), 600, "Month end"));  /* no Feb 31 */
        CHECK(total(&v, "Second Tuesday") == 3 && has(&v, D(2027, 1, 12), 600, "Second Tuesday") &&
              has(&v, D(2027, 2, 9), 600, "Second Tuesday"));
        CHECK(total(&v, "Last Tuesday") == 3 && has(&v, D(2027, 1, 26), 600, "Last Tuesday") &&
              has(&v, D(2027, 2, 23), 600, "Last Tuesday"));
        CHECK(total(&v, "Yearly") == 2 && has(&v, D(2027, 3, 15), ALL_DAY, "Yearly"));
        CHECK(total(&v, "Skipped") == 2 && !has(&v, D(2026, 12, 8), -2, "Skipped") &&
              has(&v, D(2026, 12, 15), 900, "Skipped"));
        CHECK(total(&v, "Once") == 1);
        for (size_t i = 0; i < v.count; i++) CHECK(v.items[i].series != 0 && v.items[i].source == 0);
        for (size_t i = 0; i < v.count; i++)
            if (!strcmp(v.items[i].title, "Once")) CHECK(v.items[i].series == once);

        char text[96];
        cal_repeat_text(REPEAT_MONTHLY_WEEKDAY, 0, D(2026, 12, 8), text, sizeof text);
        CHECK(!strcmp(text, "every month on the 2nd tuesday"));
        cal_repeat_text(REPEAT_MONTHLY_WEEKDAY, 0, D(2026, 12, 29), text, sizeof text);
        CHECK(!strcmp(text, "every month on the last tuesday"));
        cal_repeat_text(REPEAT_MONTHLY_DATE, 0, D(2027, 1, 31), text, sizeof text);
        CHECK(!strcmp(text, "every month on the 31st"));
        cal_repeat_text(REPEAT_MONTHLY_DATE, 0, D(2027, 1, 12), text, sizeof text);
        CHECK(!strcmp(text, "every month on the 12th"));

        /* Saved and read back, the repeats are the same. */
        char path[] = "/tmp/braille-calendar-repeat-XXXXXX";
        int fd = mkstemp(path);
        CHECK(fd >= 0);
        close(fd);
        CHECK(cal_save(&own, path) == 0);
        Calendar back, v2;
        cal_init(&back);
        cal_init(&v2);
        CHECK(cal_load(&back, path) == 0 && back.count == own.count);
        ics_expand(&back, &v2, D(2026, 1, 1), D(2027, 12, 31));
        CHECK(v2.count == v.count);
        cal_sort(&v2);
        int same = v2.count == v.count;
        for (size_t i = 0; same && i < v.count; i++)
            same = v.items[i].day == v2.items[i].day && v.items[i].minute == v2.items[i].minute &&
                   !strcmp(v.items[i].title, v2.items[i].title);
        CHECK(same);
        unlink(path);
        cal_free(&own); cal_free(&v); cal_free(&back); cal_free(&v2);
    }

    /* Every week on chosen days, and changed occurrences remembered by their series. */
    {
        CHECK(cal_parse_days("tuesday and thursday") == ((1 << 2) | (1 << 4)));
        CHECK(cal_parse_days("Mon, wed, fri") == ((1 << 1) | (1 << 3) | (1 << 5)));
        CHECK(cal_parse_days("tu th") == ((1 << 2) | (1 << 4)));
        CHECK(cal_parse_days("") == 0);
        CHECK(cal_parse_days("tuesday and lunch") == -1);
        CHECK(cal_parse_days("t") == -1);              /* too short: tuesday or thursday? */
        Calendar own, v;
        cal_init(&own);
        cal_init(&v);
        uint32_t tt = cal_add(&own, D(2026, 12, 1), 720, "Tue Thu", "");   /* a Tuesday */
        cal_set_repeat(&own, tt, REPEAT_WEEKLY_DAYS, cal_parse_days("tuesday and thursday"), 0, 5);
        uint32_t fri = cal_add(&own, D(2026, 12, 1), 600, "Fridays", "");  /* a Tuesday: starts on Friday */
        cal_set_repeat(&own, fri, REPEAT_WEEKLY_DAYS, cal_parse_days("friday"), D(2026, 12, 18), 0);
        ics_expand(&own, &v, D(2026, 1, 1), D(2027, 12, 31));
        CHECK(total(&v, "Tue Thu") == 5 && has(&v, D(2026, 12, 1), 720, "Tue Thu") &&
              has(&v, D(2026, 12, 3), 720, "Tue Thu") && has(&v, D(2026, 12, 15), 720, "Tue Thu") &&
              !has(&v, D(2026, 12, 17), -2, "Tue Thu"));
        CHECK(total(&v, "Fridays") == 3 && !has(&v, D(2026, 12, 1), -2, "Fridays") &&
              has(&v, D(2026, 12, 4), 600, "Fridays") && has(&v, D(2026, 12, 18), 600, "Fridays"));
        char text[96];
        cal_repeat_text(REPEAT_WEEKLY_DAYS, cal_parse_days("thu tue"), D(2026, 12, 1), text, sizeof text);
        CHECK(!strcmp(text, "every week on tuesday and thursday"));
        cal_repeat_text(REPEAT_WEEKLY_DAYS, cal_parse_days("sun mon fri"), D(2026, 12, 1), text, sizeof text);
        CHECK(!strcmp(text, "every week on monday, friday and sunday"));

        /* One occurrence changed on its own: it remembers its series, also once saved and read back. */
        Appointment *series = cal_find(&own, tt);
        CHECK(series && series->uid != 0);
        uint32_t uid = series->uid;
        uint32_t changed = cal_add(&own, D(2026, 12, 8), 780, "Tue Thu moved", "");
        cal_find(&own, changed)->from = uid;
        cal_add_exdate(&own, tt, D(2026, 12, 8));
        CHECK(cal_count_from(&own, uid) == 1);
        char path[] = "/tmp/braille-calendar-days-XXXXXX";
        int fd = mkstemp(path);
        CHECK(fd >= 0);
        close(fd);
        CHECK(cal_save(&own, path) == 0);
        Calendar back;
        cal_init(&back);
        CHECK(cal_load(&back, path) == 0 && back.count == own.count);
        uint32_t back_uid = 0;
        for (size_t i = 0; i < back.count; i++) {
            if (!strcmp(back.items[i].title, "Tue Thu")) {
                back_uid = back.items[i].uid;
                CHECK(back.items[i].repeat == REPEAT_WEEKLY_DAYS && back.items[i].days == ((1 << 2) | (1 << 4)) &&
                      back.items[i].count == 5 && back.items[i].nex == 1);
            }
        }
        CHECK(back_uid == uid && cal_count_from(&back, uid) == 1);
        CHECK(cal_remove_from(&back, uid) == 1 && cal_count_from(&back, uid) == 0 && back.count == own.count - 1);
        /* A new series gets a uid no other appointment uses. */
        uint32_t other = cal_add(&back, D(2027, 1, 1), 0, "Other", "");
        cal_set_repeat(&back, other, REPEAT_YEARLY, 0, 0, 0);
        CHECK(cal_find(&back, other)->uid > uid);
        unlink(path);
        cal_free(&own); cal_free(&v); cal_free(&back);
    }

    /* Reminders. */
    {
        Calendar own, v, outside;
        cal_init(&own);
        cal_init(&v);
        cal_init(&outside);
        long day = D(2027, 1, 5);
        long long midnight = (long long)day * 1440;
        cal_add(&own, day, 15 * 60, "Dentist", "");                       /* default: 15 before */
        uint32_t none = cal_add(&own, day, 16 * 60, "Quiet", "");
        cal_find(&own, none)->remind = REMIND_NONE;
        uint32_t hour = cal_add(&own, day, 18 * 60, "Dinner", "");
        cal_find(&own, hour)->remind = 60;
        cal_add(&own, day, ALL_DAY, "Birthday", "");                      /* all day: none by default */
        uint32_t ad = cal_add(&own, day + 1, ALL_DAY, "Trip", "");
        cal_find(&own, ad)->remind = 1440;                               /* a day before 9:00 am */
        uint32_t wk = cal_add(&own, day, 8 * 60, "Gym", "");
        cal_set_repeat(&own, wk, REPEAT_DAILY, 0, 0, 3);
        cal_find(&own, wk)->remind = 0;                                  /* at the time */
        cal_append(&outside, day, 10 * 60, "Board", "", 2);                 /* outside: default 15 */
        ics_expand(&own, &v, day - 10, day + 10);
        cal_sort(&v);
        Reminder r[16];
        size_t n = cal_reminders_between(&v, &outside, midnight - 1440, midnight + 2 * 1440 - 1, 15, 1, r, 16);
        /* Trip (Jan 5 9:00, for Jan 6), Gym 8:00, Board 9:45, Dentist 14:45, Dinner 17:00, Gym Jan 6 8:00. */
        CHECK(n == 6);
        CHECK(n >= 6 && !strcmp(r[0].title, "Gym") && r[0].at == midnight + 8 * 60);
        CHECK(n >= 6 && !strcmp(r[1].title, "Trip") && r[1].at == midnight + 9 * 60);
        CHECK(n >= 6 && !strcmp(r[2].title, "Board") && r[2].at == midnight + 9 * 60 + 45 && r[2].source == 2);
        CHECK(n >= 6 && !strcmp(r[3].title, "Dentist") && r[3].at == midnight + 14 * 60 + 45);
        CHECK(n >= 6 && !strcmp(r[4].title, "Dinner") && r[4].at == midnight + 17 * 60);
        CHECK(n >= 6 && !strcmp(r[5].title, "Gym") && r[5].at == midnight + 1440 + 8 * 60);
        /* Outside calendars switched off. */
        CHECK(cal_reminders_between(&v, &outside, midnight - 1440, midnight + 2 * 1440 - 1, 15, 0, r, 16) == 5);
        /* No default lead: only those with their own. */
        CHECK(cal_reminders_between(&v, NULL, midnight - 1440, midnight + 2 * 1440 - 1, -1, 1, r, 16) == 4);
        /* FROM is exclusive and TO inclusive, so each comes once across back-to-back windows. */
        size_t a = cal_reminders_between(&v, &outside, midnight - 1440, midnight + 14 * 60 + 45, 15, 1, r, 16);
        size_t b = cal_reminders_between(&v, &outside, midnight + 14 * 60 + 45, midnight + 2 * 1440 - 1, 15, 1, r, 16);
        CHECK(a + b == 6);
        /* The same occurrence has the same key on every run, and different ones differ. */
        Reminder r2[16];
        cal_reminders_between(&v, &outside, midnight - 1440, midnight + 2 * 1440 - 1, 15, 1, r, 16);
        cal_reminders_between(&v, &outside, midnight - 1440, midnight + 2 * 1440 - 1, 15, 1, r2, 16);
        CHECK(r[3].key == r2[3].key && r[0].key != r[5].key);

        char text[160];
        Reminder dentist = r[3];
        cal_reminder_text(&dentist, midnight + 14 * 60 + 45, 0, text, sizeof text);
        CHECK(!strcmp(text, "Dentist, 3:00 pm, in 15 minutes"));
        cal_reminder_text(&dentist, midnight + 15 * 60, 0, text, sizeof text);
        CHECK(!strcmp(text, "Dentist, 3:00 pm, now"));
        cal_reminder_text(&dentist, midnight + 13 * 60, 1, text, sizeof text);
        CHECK(!strcmp(text, "Dentist, 15:00, in 2 hours"));
        Reminder trip = r[1];
        cal_reminder_text(&trip, midnight + 9 * 60, 0, text, sizeof text);
        CHECK(!strcmp(text, "Trip, tomorrow"));

        /* Saved and read back, reminders are kept; the default isn't written. */
        char path[] = "/tmp/braille-calendar-remind-XXXXXX";
        int fd = mkstemp(path);
        CHECK(fd >= 0);
        close(fd);
        CHECK(cal_save(&own, path) == 0);
        Calendar back;
        cal_init(&back);
        CHECK(cal_load(&back, path) == 0 && back.count == own.count);
        for (size_t i = 0; i < back.count; i++) {
            const Appointment *x = &back.items[i];
            if (!strcmp(x->title, "Quiet")) CHECK(x->remind == REMIND_NONE);
            if (!strcmp(x->title, "Dinner")) CHECK(x->remind == 60);
            if (!strcmp(x->title, "Dentist")) CHECK(x->remind == REMIND_DEFAULT);
            if (!strcmp(x->title, "Gym")) CHECK(x->remind == 0 && x->repeat == REPEAT_DAILY && x->count == 3);
        }
        FILE *ff = fopen(path, "r");
        char lineb[1024];
        while (ff && fgets(lineb, sizeof lineb, ff))
            if (strstr(lineb, "Dentist")) CHECK(!strchr(strchr(lineb, '\t') + 1 + strcspn(strchr(lineb, '\t') + 1, "\t") + 1 + strcspn(strchr(strchr(lineb, '\t') + 1, '\t') + 1, "\t") + 1, '\t'));
        if (ff) fclose(ff);
        unlink(path);
        cal_free(&own); cal_free(&v); cal_free(&outside); cal_free(&back);
    }

    /* A real published calendar, if a path is given (prints counts only, nothing private). */
    const char *real = getenv("ICS_FILE");
    if (real) {
        FILE *f = fopen(real, "rb");
        if (f) {
            static char buf[4 << 20];
            size_t len = fread(buf, 1, sizeof buf, f);
            fclose(f);
            Calendar r;
            cal_init(&r);
            long today = cal_today();
            int got = ics_load(&r, buf, len, 1, today - 90, today + 400);
            size_t vevents = 0;
            for (const char *p = buf; (p = strstr(p, "BEGIN:VEVENT")); p++) vevents++;
            printf("real calendar: %zu events in the file, %d occurrences in the window\n", vevents, got);
            cal_free(&r);
        }
    }

    cal_free(&c);
    cal_free(&bad);
    if (failures) { fprintf(stderr, "%d failure(s)\n", failures); return 1; }
    puts("all ics tests passed");
    return 0;
}
