/* Host tests for ics.c: cc -Isource tests/test_ics.c source/ics.c source/calendar.c && ./a.out
 * Runs in Africa/Johannesburg time (UTC+2, no daylight saving), as the user's display does. */
#include "ics.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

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
