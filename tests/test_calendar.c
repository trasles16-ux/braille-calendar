/* Host tests for calendar.c: cc -I../source test_calendar.c ../source/calendar.c && ./a.out */
#include "calendar.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int failures;
#define CHECK(cond) do { if (!(cond)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)
#define CHECK_STR(a, b) do { if (strcmp((a), (b))) { fprintf(stderr, "FAIL %s:%d: \"%s\" != \"%s\"\n", __FILE__, __LINE__, (a), (b)); failures++; } } while (0)

static long D(int y, int m, int d) { return cal_days_from_civil(y, m, d); }

static void test_dates(void) {
    CHECK(D(1970, 1, 1) == 0);
    CHECK(cal_weekday(D(1970, 1, 1)) == 4);            /* Thursday */
    CHECK(cal_weekday(D(2026, 12, 5)) == 6);           /* Saturday */
    CHECK(cal_weekday(D(2000, 2, 29)) == 2);           /* Tuesday */
    for (long day = D(1999, 1, 1); day < D(2031, 1, 1); day++) {
        CivilDate c = cal_civil_from_days(day);
        if (D(c.year, c.month, c.day) != day) { CHECK(!"round trip"); break; }
    }
    CHECK(cal_week_start(D(2026, 12, 5), 0) == D(2026, 11, 29));   /* Sunday */
    CHECK(cal_week_start(D(2026, 12, 5), 1) == D(2026, 11, 30));   /* Monday */
    CHECK(cal_week_start(D(2026, 11, 29), 1) == D(2026, 11, 23));  /* a Sunday, Monday-first */
    CHECK(cal_days_in_month(2024, 2) == 29 && cal_days_in_month(2100, 2) == 28);
    char s[64];
    cal_format_date_long(D(2026, 12, 5), s, sizeof s);
    CHECK_STR(s, "saturday december 5 2026");
    cal_format_date_short(D(2026, 1, 9), s, sizeof s);
    CHECK_STR(s, "01/09/2026");
}

static void test_parse_date(void) {
    long d, today = D(2026, 12, 5);   /* a Saturday */
    CHECK(cal_parse_date("12/25/2026", today, &d) == 0 && d == D(2026, 12, 25));
    CHECK(cal_parse_date(" 12/25 ", today, &d) == 0 && d == D(2026, 12, 25));
    CHECK(cal_parse_date("1-2-26", today, &d) == 0 && d == D(2026, 1, 2));
    CHECK(cal_parse_date("2026-03-04", today, &d) == 0 && d == D(2026, 3, 4));
    CHECK(cal_parse_date("2/29/2028", today, &d) == 0);
    CHECK(cal_parse_date("2/29/2027", today, &d) < 0);
    CHECK(cal_parse_date("13/1/2026", today, &d) < 0);
    CHECK(cal_parse_date("", today, &d) < 0);
    /* The Ends field tries a date first: day-first dates are dates, bare numbers are not. */
    CHECK(cal_parse_date("25 december", today, &d) == 0 && d == D(2026, 12, 25));
    CHECK(cal_parse_date("31 december 2027", today, &d) == 0 && d == D(2027, 12, 31));
    CHECK(cal_parse_date("10", today, &d) < 0);
    CHECK(cal_parse_date("10 times", today, &d) < 0);
    CHECK(cal_parse_date("1", today, &d) < 0);
    CHECK(cal_parse_date("999", today, &d) < 0);
    CHECK(cal_parse_date("12/25/2026/1", today, &d) < 0);
    /* No year: a date already past this year rolls to next year; today itself does not. */
    CHECK(cal_parse_date("1/5", today, &d) == 0 && d == D(2027, 1, 5));
    CHECK(cal_parse_date("12/5", today, &d) == 0 && d == today);
    CHECK(cal_parse_date("12/4", today, &d) == 0 && d == D(2027, 12, 4));
    /* Words, as the firmware hands back contracted braille typing. */
    CHECK(cal_parse_date("today", today, &d) == 0 && d == today);
    CHECK(cal_parse_date("Tomorrow", today, &d) == 0 && d == today + 1);
    CHECK(cal_parse_date("yesterday", today, &d) == 0 && d == today - 1);
    CHECK(cal_parse_date("saturday", today, &d) == 0 && d == today);
    CHECK(cal_parse_date("friday", today, &d) == 0 && d == D(2026, 12, 11));
    CHECK(cal_parse_date("mon", today, &d) == 0 && d == D(2026, 12, 7));
    CHECK(cal_parse_date("next friday", today, &d) == 0 && d == D(2026, 12, 18));
    CHECK(cal_parse_date("december 25", today, &d) == 0 && d == D(2026, 12, 25));
    CHECK(cal_parse_date("Dec 25th, 2027", today, &d) == 0 && d == D(2027, 12, 25));
    CHECK(cal_parse_date("25 december", today, &d) == 0 && d == D(2026, 12, 25));
    CHECK(cal_parse_date("1st jan", today, &d) == 0 && d == D(2027, 1, 1));
    CHECK(cal_parse_date("sept 3 26", today, &d) == 0 && d == D(2026, 9, 3));
    CHECK(cal_parse_date("february 30", today, &d) < 0);
    CHECK(cal_parse_date("de 25", today, &d) < 0);
    CHECK(cal_parse_date("decembers 25", today, &d) < 0);
    CHECK(cal_parse_date("december", today, &d) < 0);
    CHECK(cal_parse_date("december june 5", today, &d) < 0);
    CHECK(cal_parse_date("next", today, &d) < 0);
    CHECK(cal_parse_date("soon", today, &d) < 0);
    CHECK(cal_parse_date("12/25 at 3", today, &d) < 0);
    /* Relative dates (issue #1): f2w, b2y and wordier forms. */
    CHECK(cal_parse_date("f2w", today, &d) == 0 && d == today + 14);
    CHECK(cal_parse_date("b2y", today, &d) == 0 && d == D(2024, 12, 5));
    CHECK(cal_parse_date("F3D", today, &d) == 0 && d == today + 3);
    CHECK(cal_parse_date("b1m", today, &d) == 0 && d == D(2026, 11, 5));
    CHECK(cal_parse_date("+10d", today, &d) == 0 && d == today + 10);
    CHECK(cal_parse_date("-1w", today, &d) == 0 && d == today - 7);
    CHECK(cal_parse_date("f 2 weeks", today, &d) < 0);          /* f must be followed by a number */
    CHECK(cal_parse_date("f2 weeks", today, &d) == 0 && d == today + 14);
    CHECK(cal_parse_date("in 3 days", today, &d) == 0 && d == today + 3);
    CHECK(cal_parse_date("3 days", today, &d) == 0 && d == today + 3);
    CHECK(cal_parse_date("2 weeks ago", today, &d) == 0 && d == today - 14);
    CHECK(cal_parse_date("a month ago", today, &d) == 0 && d == D(2026, 11, 5));
    CHECK(cal_parse_date("in a year", today, &d) == 0 && d == D(2027, 12, 5));
    CHECK(cal_parse_date("next week", today, &d) == 0 && d == today + 7);
    CHECK(cal_parse_date("last month", today, &d) == 0 && d == D(2026, 11, 5));
    CHECK(cal_parse_date("next year", today, &d) == 0 && d == D(2027, 12, 5));
    CHECK(cal_parse_date("in 3 days ago", today, &d) < 0);
    CHECK(cal_parse_date("next fortnight", today, &d) < 0);
    CHECK(cal_parse_date("f2x", today, &d) < 0);
    /* Still dates, not relative: */
    CHECK(cal_parse_date("next friday", today, &d) == 0 && d == D(2026, 12, 18));
    CHECK(cal_parse_date("25 december", today, &d) == 0 && d == D(2026, 12, 25));
    CHECK(cal_parse_date("2026-03-04", today, &d) == 0 && d == D(2026, 3, 4));
    /* Month and year moves keep the day, or the month's last day. */
    CHECK(cal_add_months(D(2026, 1, 31), 1) == D(2026, 2, 28));
    CHECK(cal_add_months(D(2028, 1, 31), 1) == D(2028, 2, 29));
    CHECK(cal_add_months(D(2026, 3, 31), -1) == D(2026, 2, 28));
    CHECK(cal_add_months(D(2026, 12, 15), 1) == D(2027, 1, 15));
    CHECK(cal_add_months(D(2026, 1, 15), -1) == D(2025, 12, 15));
    CHECK(cal_add_months(D(2026, 1, 15), -25) == D(2023, 12, 15));
    CHECK(cal_move(D(2028, 2, 29), 1, 'y') == D(2029, 2, 28));
    CHECK(cal_move(today, -3, 'd') == today - 3);

    /* The form shows "december 5 2026"; it must read back to the same day. */
    for (long day = D(2026, 1, 1); day < D(2028, 1, 1); day++) {
        CivilDate c = cal_civil_from_days(day);
        char s[64];
        snprintf(s, sizeof s, "%s %d %d", cal_month_names[c.month], c.day, c.year);
        if (cal_parse_date(s, today, &d) != 0 || d != day) { CHECK(!"form date round trip"); break; }
    }
}

static void test_parse_time(void) {
    int m;
    CHECK(cal_parse_time("", &m) == 1);
    CHECK(cal_parse_time("   ", &m) == 1);
    CHECK(cal_parse_time("9", &m) == 0 && m == 9 * 60);
    CHECK(cal_parse_time("930", &m) == 0 && m == 9 * 60 + 30);
    CHECK(cal_parse_time("0930", &m) == 0 && m == 9 * 60 + 30);
    CHECK(cal_parse_time("9:30", &m) == 0 && m == 9 * 60 + 30);
    CHECK(cal_parse_time("9.30", &m) == 0 && m == 9 * 60 + 30);
    CHECK(cal_parse_time("9:30pm", &m) == 0 && m == 21 * 60 + 30);
    CHECK(cal_parse_time("9:30 P.M.", &m) == 0 && m == 21 * 60 + 30);
    CHECK(cal_parse_time("930p", &m) == 0 && m == 21 * 60 + 30);
    CHECK(cal_parse_time("2pm", &m) == 0 && m == 14 * 60);
    CHECK(cal_parse_time("12am", &m) == 0 && m == 0);
    CHECK(cal_parse_time("12:15 pm", &m) == 0 && m == 12 * 60 + 15);
    CHECK(cal_parse_time("21:30", &m) == 0 && m == 21 * 60 + 30);
    CHECK(cal_parse_time("noon", &m) == 0 && m == 720);
    CHECK(cal_parse_time("Midnight", &m) == 0 && m == 0);
    CHECK(cal_parse_time("24:00", &m) < 0);
    CHECK(cal_parse_time("13pm", &m) < 0);
    CHECK(cal_parse_time("9:60", &m) < 0);
    CHECK(cal_parse_time("9:3", &m) < 0);
    CHECK(cal_parse_time("12345", &m) < 0);
    CHECK(cal_parse_time("soon", &m) < 0);
    CHECK(cal_parse_time("9am please", &m) < 0);
    char s[32];
    cal_format_time(9 * 60 + 5, 0, s, sizeof s); CHECK_STR(s, "9:05 am");
    cal_format_time(0, 0, s, sizeof s); CHECK_STR(s, "12:00 am");
    cal_format_time(12 * 60, 0, s, sizeof s); CHECK_STR(s, "12:00 pm");
    cal_format_time(21 * 60 + 30, 1, s, sizeof s); CHECK_STR(s, "21:30");
    cal_format_time(ALL_DAY, 0, s, sizeof s); CHECK_STR(s, "all day");
    /* What the form shows when editing must parse back to the same time. */
    for (int t = 0; t < 1440; t++)
        for (int c24 = 0; c24 < 2; c24++) {
            cal_format_time(t, c24, s, sizeof s);
            if (cal_parse_time(s, &m) != 0 || m != t) { CHECK(!"format/parse round trip"); t = 1440; break; }
        }
}

static void test_week_line(void) {
    Calendar cal;
    cal_init(&cal);
    long sun = D(2026, 11, 29), today = D(2026, 12, 5);
    cal_add(&cal, D(2026, 12, 1), 600, "dentist", "");
    cal_add(&cal, today, ALL_DAY, "party", "");
    char text[WEEK_CELLS + 1];
    uint8_t dots[WEEK_CELLS];
    cal_week_line(&cal, NULL, sun, today, 0, text, dots);
    CHECK(strlen(text) == WEEK_CELLS);
    CHECK_STR(text, "29 30  1  2  3  4  5");
    cal_week_line(&cal, NULL, sun, today, 1, text, dots);
    CHECK_STR(text, "su mo tu we th fr sa");
    /* Tuesday (slot 2, cells 6-7) has an appointment: dot 7. Saturday (slot 6, cells 18-19) is today
     * and has one: dots 7 and 8. Separators and other days carry nothing. */
    CHECK(dots[6] == 0x40 && dots[7] == 0x40 && dots[8] == 0);
    CHECK(dots[18] == 0xC0 && dots[19] == 0xC0);
    for (int i = 0; i < 6; i++) CHECK(dots[i] == 0);
    for (int i = 9; i < 18; i++) CHECK(dots[i] == 0);

    CHECK(cal_route_to_day(0) == 0 && cal_route_to_day(1) == 0 && cal_route_to_day(2) == 0);
    CHECK(cal_route_to_day(3) == 1 && cal_route_to_day(17) == 5);
    CHECK(cal_route_to_day(18) == 6 && cal_route_to_day(19) == 6);
    CHECK(cal_route_to_day(20) == -1 && cal_route_to_day(39) == -1);

    char speech[512];
    cal_week_speech(&cal, NULL, sun, today, speech, sizeof speech);
    CHECK_STR(speech, "November 29 to december 5 2026. Today is saturday. Appointments: tuesday 1, saturday 1.");
    cal_week_speech(&cal, NULL, D(2026, 12, 27), today, speech, sizeof speech);
    CHECK_STR(speech, "December 27 2026 to january 2 2027. No appointments.");
    cal_free(&cal);
}

static void test_store(void) {
    Calendar cal;
    cal_init(&cal);
    long day = D(2026, 12, 5);
    uint32_t late = cal_add(&cal, day, 17 * 60, "dinner\twith tabs", "line one\nline two");
    uint32_t early = cal_add(&cal, day, 9 * 60, "  dentist  ", "bring card");
    uint32_t allday = cal_add(&cal, day, ALL_DAY, "caf\xc3\xa9 day", "");
    cal_add(&cal, day + 1, 8 * 60, "other day", "");
    CHECK(late && early && allday);
    Appointment *list[8];
    CHECK(cal_list_day(&cal, day, list, 8) == 3);
    CHECK(list[0]->id == allday && list[1]->id == early && list[2]->id == late);
    CHECK_STR(list[1]->title, "dentist");
    CHECK_STR(list[2]->title, "dinner with tabs");
    CHECK_STR(list[2]->note, "line one line two");

    char path[] = "/tmp/braille-calendar-test-XXXXXX";
    int fd = mkstemp(path);
    CHECK(fd >= 0);
    close(fd);
    CHECK(cal_save(&cal, path) == 0);
    Calendar back;
    cal_init(&back);
    CHECK(cal_load(&back, path) == 0);
    CHECK(back.count == 4);
    CHECK(cal_list_day(&back, day, list, 8) == 3);
    CHECK(list[0]->minute == ALL_DAY && !strcmp(list[0]->title, "caf\xc3\xa9 day"));
    CHECK(list[1]->minute == 540 && !strcmp(list[1]->note, "bring card"));

    /* Update moves it to another day and keeps order; remove deletes it. */
    CHECK(cal_update(&cal, early, day + 1, 7 * 60, "dentist", "") == 0);
    CHECK(cal_count_on(&cal, day) == 2 && cal_count_on(&cal, day + 1) == 2);
    CHECK(cal_list_day(&cal, day + 1, list, 8) == 2 && list[0]->id == early);
    CHECK(cal_remove(&cal, early) == 0 && cal_remove(&cal, early) == -1);
    CHECK(cal_count_on(&cal, day + 1) == 1);

    /* Bad lines are skipped, good ones kept. */
    FILE *f = fopen(path, "w");
    fputs("garbage\n2026-02-30\t09:00\tbad date\t\n2026-12-05\t25:00\tbad time\t\n"
          "2026-12-05\t-\tok\n2026-12-06\t08:15\tfine\tnote\n", f);
    fclose(f);
    Calendar mixed;
    cal_init(&mixed);
    CHECK(cal_load(&mixed, path) == 0 && mixed.count == 2);
    CHECK(mixed.count == 2 && !strcmp(mixed.items[0].title, "ok") && mixed.items[1].minute == 495);

    /* A missing file is an empty calendar. */
    unlink(path);
    Calendar empty;
    cal_init(&empty);
    CHECK(cal_load(&empty, path) == 0 && empty.count == 0);

    /* Truncation never splits a UTF-8 character. */
    char longtitle[TITLE_MAX + 8];
    memset(longtitle, 'a', TITLE_MAX - 2);
    strcpy(longtitle + TITLE_MAX - 2, "\xc3\xa9\xc3\xa9");
    uint32_t id = cal_add(&empty, day, 0, longtitle, "");
    Appointment *a = cal_find(&empty, id);
    CHECK(a && strlen(a->title) == TITLE_MAX - 2);

    cal_free(&cal); cal_free(&back); cal_free(&mixed); cal_free(&empty);
}

int main(void) {
    test_dates();
    test_parse_date();
    test_parse_time();
    test_week_line();
    test_store();
    if (failures) { fprintf(stderr, "%d failure(s)\n", failures); return 1; }
    puts("all calendar tests passed");
    return 0;
}
