/* Braille Calendar: a week on one 20-cell line, routing keys open a day.
 *
 * Screens
 *   0        root surface: the week line, drawn by the app
 *   10       list: the open day's appointments and "new appointment"
 *   20 / 21  form: new or edit appointment (alternating ids, so a re-shown form never reuses
 *            the id of one whose answer is still being read)
 *   30       choice: what to do with an appointment
 *   31       question: confirm delete
 *   40       message: an error or the week summary
 *   41       document: an appointment's details
 *   50       document: help
 *   60       value: go to a date
 */
#define _DEFAULT_SOURCE   /* not _GNU_SOURCE: it binds sscanf/strtol to glibc 2.38 symbols the reader lacks */
#include "app.h"
#include "calendar.h"
#include "ics.h"
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define APP_NAME "braille calendar"
#define SERVICE "com.humanware.app.braille_calendar"
#define DEFAULT_DIR "/opt/var/lib/braille-calendar"
#define LOCK_PATH "/tmp/braille-calendar.lock"
#define LOG_PATH "/tmp/braille-calendar.log"
/* Outside calendars: "Label: https://..." lines, copied here from a computer. Only root reads it. */
#define SOURCES_PATH "/opt/etc/braille-calendar/calendars.txt"
#define SOURCES_MAX 32
#define REFRESH_SECONDS (30 * 60)

enum { SCREEN_DAY = 10, SCREEN_FORM_A = 20, SCREEN_FORM_B = 21, SCREEN_APPT_MENU = 30,
       SCREEN_CONFIRM_DELETE = 31, SCREEN_SCOPE = 32, SCREEN_ALSO = 33, SCREEN_MESSAGE = 40, SCREEN_DETAILS = 41, SCREEN_HELP = 50,
       SCREEN_GOTO = 60, SCREEN_ZONE = 70 };
enum { ROW_HEADER = 1, ROW_NEW = 2, ROW_APPT = 1000, ROW_EXT = 0x40000000 };   /* + an id */
enum { FIELD_TITLE = 1, FIELD_TIME = 2, FIELD_DATE = 3, FIELD_NOTE = 4, FIELD_REPEAT = 5, FIELD_ENDS = 6, FIELD_DAYS = 7 };
enum { SCOPE_ONE = 1, SCOPE_ALL = 2 };
enum { MENU_EDIT = 1, MENU_DELETE = 2, MENU_DETAILS = 3 };
enum { FEEDBACK_ERROR = 6, FEEDBACK_INVALID = 8 };
#define FIELD_BUFFER 2048

static volatile sig_atomic_t stopping;
static BreadApp *app;
static int cells;
static Calendar cal;
static Calendar ext;               /* the outside calendars' appointments, read only */
static Calendar view;              /* your own as occurrences: repeating ones once per day */
static long win_from, win_to;      /* the days VIEW and EXT hold */
static char source_labels[SOURCES_MAX + 1][64], source_urls[SOURCES_MAX + 1][1024];
static int source_count;
static char feeds_dir[PATH_MAX - 64];   /* room for "/xxxxxxxx.ics.tmp" after it */
static pid_t fetch_pid;           /* the download running, or 0 */
static int fetch_manual;          /* started with r: say how it went */
static time_t last_fetch;
static char cal_path[PATH_MAX], settings_path[PATH_MAX];

static struct { int monday_first, clock24, show_names, zone_asked; char zone[64]; } settings;

static long today, week_start, sel_day;   /* sel_day: the selected day, which Enter opens */
static int day_open;            /* SCREEN_DAY is on the stack */
static long open_day;           /* the day it shows */
static char **day_labels;       /* its row labels, kept until the next refresh */
static size_t day_label_count;
/* The appointment the menu, delete question or details are about: its id in CAL (a whole series
 * for a repeating one), and the day of the occurrence chosen. */
static uint32_t menu_series;
static long menu_day;
static int menu_repeating, menu_action;   /* menu_action: MENU_EDIT or MENU_DELETE awaiting a scope */
static uint32_t split_series;  /* the form changes one occurrence of this series: */
static long split_day;         /* this day, left out of it when the form is saved */
static uint32_t also_uid;      /* deleting a series: its uid, while asking about the ones changed */
static uint32_t editing_id;     /* 0: the form makes a new appointment */
static uint32_t form_screen;    /* the form now open, or 0 */

typedef struct { char title[FIELD_BUFFER], time[FIELD_BUFFER], date[FIELD_BUFFER], note[FIELD_BUFFER],
                 ends[FIELD_BUFFER], days[FIELD_BUFFER]; int repeat; } FormValues;

static const char help_text[] =
    /* Keys to type (t, n, g...) stay lowercase; the sentences after them start with a capital. */
    "Braille calendar help.\n\n"
    "Week view. The display shows 7 days, sunday first unless you change it. Each day is 2 cells "
    "followed by a blank cell. Dot 8 under a day marks today. Dot 7 under a day means it has "
    "appointments.\n\n"
    "Press the routing key over a day to open it.\n"
    "One day is selected: today, at first. Moving shows the selected day and its appointments.\n"
    "Space with dot 3, or dot 6: The day before, or after.\n"
    "Space with dot 2, or dot 5: The week before, or after.\n"
    "Space with dots 1 3, or dots 4 6: The month before, or after.\n"
    "Space with dots 1 2 3, or dots 4 5 6: The year before, or after.\n"
    "Pan left, or previous: The week before. Pan right, or next: The week after.\n"
    "Enter, or dot 8: Open the selected day.\n"
    "t: Select today.\n"
    "n: New appointment on the selected day.\n"
    "g: Go to a date.\n"
    "s: Summary of the week.\n"
    "r: Update the outside calendars now.\n"
    "z: Choose your time zone, for outside calendars' times.\n"
    "d: Switch between dates and weekday names (su mo tu we th fr sa).\n"
    "m: Start weeks on monday or on sunday.\n"
    "c: Switch between 12 and 24 hour times.\n"
    "h: This help.\n"
    "Exit: Back to the main menu. The calendar keeps your place.\n\n"
    "Day view. A list of the day's appointments in time order, then new appointment. Press enter "
    "on new appointment to add one. Press enter or the menu key on an appointment to edit it, "
    "delete it or read its details. Exit returns to the week.\n"
    "Repeating appointments. In the form, choose how it repeats, and when it ends: leave Ends blank "
    "for never, or type a date or a number of times. For every week on chosen days, type the days, "
    "such as tuesday and thursday. Editing or deleting one asks whether you mean just this one or "
    "the whole series. Deleting a series asks whether to delete the ones you changed on their own "
    "too.\n\n"
    "Outside calendars. Appointments from Outlook, Google and other calendars show with the "
    "calendar's name in brackets, and count for dot 7. They are read only: press enter on one to "
    "read it, and change it in that calendar. They update when the calendar opens, every half "
    "hour, and when you press r, over Wi-Fi; the last copy is kept for when there is none. To add "
    "calendars, copy a file of lines such as Work: https://... to the display, as the README says.\n\n"
    "Typing. Times, dates and everything else are typed in your own braille, contracted or not. "
    "Only the week line is in computer braille, so that 7 days fit.\n"
    "Times: 9:30 am, 930p, 2pm, 14:30, noon. Leave the time blank for an all day appointment.\n"
    "Dates: today, tomorrow, friday, next friday, december 25, dec 25 2026, 25 december, or "
    "month/day/year such as 12/25/2026. Without a year, a date that has passed means next year.\n"
    "In go to date, also forward or back from the selected day: f2w is forward 2 weeks, b1y back 1 "
    "year, with d for days and m for months. Or in 3 days, 2 weeks ago, next month, last year.\n";

/* ---------------------------------------------------------------- storage */

static int make_dirs(const char *path) {
    char buf[PATH_MAX];
    if (snprintf(buf, sizeof buf, "%s", path) >= (int)sizeof buf) return -1;
    for (char *p = buf + 1; *p; p++)
        if (*p == '/') {
            *p = 0;
            if (mkdir(buf, 0755) && errno != EEXIST) return -1;
            *p = '/';
        }
    return mkdir(buf, 0700) && errno != EEXIST ? -1 : 0;
}

static void load_settings(void) {
    FILE *f = fopen(settings_path, "r");
    if (!f) return;
    char line[128];
    int value;
    while (fgets(line, sizeof line, f)) {
        if (sscanf(line, "monday_first=%d", &value) == 1) settings.monday_first = !!value;
        else if (sscanf(line, "clock24=%d", &value) == 1) settings.clock24 = !!value;
        else if (sscanf(line, "show_names=%d", &value) == 1) settings.show_names = !!value;
        else if (sscanf(line, "zone_asked=%d", &value) == 1) settings.zone_asked = !!value;
        else if (!strncmp(line, "timezone=", 9)) {
            line[strcspn(line, "\r\n")] = 0;
            size_t n = strlen(line + 9);
            if (n >= sizeof settings.zone) n = sizeof settings.zone - 1;
            memcpy(settings.zone, line + 9, n);
            settings.zone[n] = 0;
        }
    }
    fclose(f);
}

static void save_settings(void) {
    char tmp[PATH_MAX + 8];
    snprintf(tmp, sizeof tmp, "%s.tmp", settings_path);
    FILE *f = fopen(tmp, "w");
    if (!f) return;
    fprintf(f, "monday_first=%d\nclock24=%d\nshow_names=%d\nzone_asked=%d\ntimezone=%s\n",
            settings.monday_first, settings.clock24, settings.show_names, settings.zone_asked,
            settings.zone);
    if (fclose(f) == 0) rename(tmp, settings_path);
    else unlink(tmp);
}

/* ---------------------------------------------------------------- time zone
 * The firmware keeps the time zone you set to itself; Linux under it runs on UTC. Outlook and
 * Google times are converted with this zone (the display's own zone database, with daylight
 * saving), and it decides when "today" changes. Your own appointments are plain local times. */

static const struct { const char *label, *zone; } zones[] = {
    {"South Africa, Johannesburg", "Africa/Johannesburg"},
    {"Zimbabwe, Mozambique, Zambia, Malawi", "Africa/Maputo"},
    {"Namibia, Windhoek", "Africa/Windhoek"},
    {"Kenya, Nairobi", "Africa/Nairobi"},
    {"Nigeria, Lagos", "Africa/Lagos"},
    {"Ghana, Accra", "Africa/Accra"},
    {"Egypt, Cairo", "Africa/Cairo"},
    {"Morocco, Casablanca", "Africa/Casablanca"},
    {"UK, London", "Europe/London"},
    {"Ireland, Dublin", "Europe/Dublin"},
    {"Portugal, Lisbon", "Europe/Lisbon"},
    {"Netherlands, Amsterdam", "Europe/Amsterdam"},
    {"Germany, Berlin", "Europe/Berlin"},
    {"France, Paris", "Europe/Paris"},
    {"Spain, Madrid", "Europe/Madrid"},
    {"Italy, Rome", "Europe/Rome"},
    {"Greece, Athens", "Europe/Athens"},
    {"Turkey, Istanbul", "Europe/Istanbul"},
    {"Russia, Moscow", "Europe/Moscow"},
    {"United Arab Emirates, Dubai", "Asia/Dubai"},
    {"Pakistan, Karachi", "Asia/Karachi"},
    {"India", "Asia/Kolkata"},
    {"Bangladesh, Dhaka", "Asia/Dhaka"},
    {"Thailand, Bangkok", "Asia/Bangkok"},
    {"Singapore", "Asia/Singapore"},
    {"Hong Kong", "Asia/Hong_Kong"},
    {"China, Shanghai", "Asia/Shanghai"},
    {"Japan, Tokyo", "Asia/Tokyo"},
    {"South Korea, Seoul", "Asia/Seoul"},
    {"Australia, Perth", "Australia/Perth"},
    {"Australia, Adelaide", "Australia/Adelaide"},
    {"Australia, Brisbane", "Australia/Brisbane"},
    {"Australia, Sydney and Melbourne", "Australia/Sydney"},
    {"New Zealand, Auckland", "Pacific/Auckland"},
    {"US, Hawaii", "Pacific/Honolulu"},
    {"US, Alaska", "America/Anchorage"},
    {"US and Canada, Pacific", "America/Los_Angeles"},
    {"US and Canada, Mountain", "America/Denver"},
    {"US, Arizona", "America/Phoenix"},
    {"US and Canada, Central", "America/Chicago"},
    {"US and Canada, Eastern", "America/New_York"},
    {"Canada, Atlantic", "America/Halifax"},
    {"Canada, Newfoundland", "America/St_Johns"},
    {"Mexico City", "America/Mexico_City"},
    {"Colombia, Bogota", "America/Bogota"},
    {"Peru, Lima", "America/Lima"},
    {"Brazil, Sao Paulo", "America/Sao_Paulo"},
    {"Argentina, Buenos Aires", "America/Argentina/Buenos_Aires"},
    {"UTC, no time zone", "UTC"},
};
enum { ZONE_COUNT = sizeof zones / sizeof *zones };

static const char *zone_label(const char *zone) {
    for (int i = 0; i < ZONE_COUNT; i++) if (!strcmp(zones[i].zone, zone)) return zones[i].label;
    return zone;
}

/* Uses the chosen zone for local time, if the display's zone database has it. */
static void apply_zone(void) {
    char path[160];
    snprintf(path, sizeof path, "/usr/share/zoneinfo/%s", settings.zone);
    if (settings.zone[0] && (access(path, R_OK) == 0 || !strcmp(settings.zone, "UTC"))) setenv("TZ", settings.zone, 1);
    else unsetenv("TZ");
    tzset();
}

static void open_zone_choice(void) {
    BrtRow rows[ZONE_COUNT];
    size_t current = 0;
    for (int i = 0; i < ZONE_COUNT; i++) {
        rows[i].id = (uint32_t)i + 1;
        rows[i].label = zones[i].label;
        if (!strcmp(zones[i].zone, settings.zone)) current = (size_t)i;
    }
    bread_app_ask_choice(app, SCREEN_ZONE, rows, ZONE_COUNT, current);
}

/* Your own appointments as occurrences on WIN_FROM..WIN_TO, for the week line and day view. */
static void rebuild_view(void) {
    cal_clear(&view);
    ics_expand(&cal, &view, win_from, win_to);
    cal_sort(&view);
}

/* Days from 90 before to 400 after AROUND and today. */
static void set_window(long around) {
    win_from = (around < today ? around : today) - 90;
    win_to = (around > today ? around : today) + 400;
}

static int save_calendar(void) {
    if (cal_save(&cal, cal_path) == 0) { rebuild_view(); return 0; }
    fprintf(stderr, "braille calendar: saving %s failed: %s\n", cal_path, strerror(errno));
    bread_app_message(app, SCREEN_MESSAGE, "Could not save the calendar.", 0, FEEDBACK_ERROR);
    return -1;
}

/* ---------------------------------------------------------------- outside calendars */

static void refresh_day(uint32_t focus_id);

static const char *source_label(uint8_t source) {
    return source >= 1 && source <= source_count ? source_labels[source] : "outside calendar";
}

/* Reads SOURCES_PATH: each line "Label: https://...", in the order given (other lines are skipped).
 * The label is what comes before the link, without its colon. */
static void load_sources(void) {
    source_count = 0;
    FILE *f = fopen(SOURCES_PATH, "r");
    if (!f) return;
    char line[1200];
    while (source_count < SOURCES_MAX && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        char *url = strstr(line, "https://");
        if (!url) url = strstr(line, "http://");
        if (!url) continue;
        char *end = url + strcspn(url, " \t");
        *end = 0;
        size_t n = (size_t)(url - line);
        while (n && (line[n - 1] == ' ' || line[n - 1] == ':' || line[n - 1] == '\t')) n--;
        int i = ++source_count;
        snprintf(source_urls[i], sizeof source_urls[i], "%s", url);
        if (n >= sizeof source_labels[i]) n = sizeof source_labels[i] - 1;
        memcpy(source_labels[i], line, n);
        source_labels[i][n] = 0;
        if (!n) snprintf(source_labels[i], sizeof source_labels[i], "calendar %d", i);
    }
    fclose(f);
}

/* Where source I's last download is kept: named by a hash of its link, so the order can change. */
static void feed_path(int i, char *out, size_t size, const char *suffix) {
    uint32_t h = 2166136261u;
    for (const char *p = source_urls[i]; *p; p++) h = (h ^ (uint8_t)*p) * 16777619u;
    snprintf(out, size, "%s/%08x.ics%s", feeds_dir, (unsigned)h, suffix);
}

/* Reads every downloaded calendar into EXT, from 90 days back to 400 ahead. */
static void load_feeds(void) {
    cal_clear(&ext);
    for (int i = 1; i <= source_count; i++) {
        char path[PATH_MAX];
        feed_path(i, path, sizeof path, "");
        FILE *f = fopen(path, "rb");
        if (!f) continue;
        fseek(f, 0, SEEK_END);
        long size = ftell(f);
        fseek(f, 0, SEEK_SET);
        char *buf = size > 0 && size < (16L << 20) ? malloc((size_t)size + 1) : NULL;
        size_t got = buf ? fread(buf, 1, (size_t)size, f) : 0;
        fclose(f);
        if (buf) {
            if (ics_load(&ext, buf, got, (uint8_t)i, win_from, win_to) < 0)
                fprintf(stderr, "braille calendar: %s is not a calendar\n", source_labels[i]);
            free(buf);
        }
    }
    cal_sort(&ext);
}

/* The downloads run in a shell script, so the child does nothing but exec it (a forked child of a
 * threaded program must not touch files or memory before exec). Arguments come in threes: the
 * temporary file, the final file and the link. A download is kept only if it is a calendar. Uses
 * Leaven's /opt/bin/wget, which handles https (the firmware's busybox wget doesn't), else curl.
 * Exits with the number that failed. */
static const char fetch_script[] =
    "PATH=/usr/bin:/bin:/usr/sbin:/sbin:/opt/bin; failed=0\n"
    "while [ $# -ge 3 ]; do\n"
    "  tmp=$1; final=$2; url=$3; shift 3; rm -f \"$tmp\"\n"
    "  if [ -x /opt/bin/wget ]; then /opt/bin/wget -q -T 60 -t 2 -O \"$tmp\" \"$url\"\n"
    "  elif [ -x /opt/bin/curl ]; then /opt/bin/curl -sfL --max-time 60 -o \"$tmp\" \"$url\"\n"
    "  elif command -v curl >/dev/null; then curl -sfL --max-time 60 -o \"$tmp\" \"$url\"\n"
    "  else wget -q -T 60 -t 2 -O \"$tmp\" \"$url\"; fi\n"
    "  if [ $? -eq 0 ] && [ \"$(head -c 15 \"$tmp\" 2>/dev/null)\" = BEGIN:VCALENDAR ]; then mv -f \"$tmp\" \"$final\"\n"
    "  else rm -f \"$tmp\"; failed=$((failed + 1)); fi\n"
    "done\n"
    "exit $failed\n";

/* Starts downloading every calendar, in the background, so the display stays responsive. */
static void start_fetch(int manual) {
    static char tmp[SOURCES_MAX + 1][PATH_MAX], final[SOURCES_MAX + 1][PATH_MAX];
    static char *argv[4 + 3 * SOURCES_MAX + 1];
    if (fetch_pid) { if (manual) bread_app_toast(app, "Already updating", 0, 0); return; }
    load_sources();
    last_fetch = time(NULL);
    if (!source_count) {
        if (manual) bread_app_message(app, SCREEN_MESSAGE, "No outside calendars. See the help.", 0, 0);
        return;
    }
    mkdir(feeds_dir, 0700);
    size_t n = 0;
    argv[n++] = "sh";
    argv[n++] = "-c";
    argv[n++] = (char *)fetch_script;
    argv[n++] = "fetch";             /* $0 */
    for (int i = 1; i <= source_count; i++) {
        feed_path(i, tmp[i], sizeof tmp[i], ".tmp");
        feed_path(i, final[i], sizeof final[i], "");
        argv[n++] = tmp[i];
        argv[n++] = final[i];
        argv[n++] = source_urls[i];
    }
    argv[n] = NULL;
    pid_t pid = fork();
    if (pid < 0) return;
    if (pid == 0) {
        execv("/bin/sh", argv);
        _exit(127);
    }
    fetch_pid = pid;
    fetch_manual = manual;
    if (manual) bread_app_toast(app, "Updating calendars", 0, 0);
}

/* Called each turn: when the download finishes, reads the calendars again. */
static void check_fetch(void) {
    if (!fetch_pid) return;
    int status;
    if (waitpid(fetch_pid, &status, WNOHANG) != fetch_pid) return;
    fetch_pid = 0;
    int failed = WIFEXITED(status) ? WEXITSTATUS(status) : source_count;
    if (failed) fprintf(stderr, "braille calendar: %d outside calendar(s) did not download\n", failed);
    load_feeds();
    refresh_day(0);
    if (fetch_manual) {
        char text[96];
        if (failed) snprintf(text, sizeof text, "%d of %d calendars could not be updated", failed, source_count);
        else snprintf(text, sizeof text, "Calendars updated");
        bread_app_toast(app, text, failed ? FEEDBACK_ERROR : 0, 0);
    }
}

/* Keeps DAY well inside the days held, moving them when it gets near an edge. */
static void ensure_window(long day) {
    if (day >= win_from + 30 && day <= win_to - 30) return;
    set_window(day);
    rebuild_view();
    load_feeds();
}

/* ---------------------------------------------------------------- day view */

static void free_day_labels(void) {
    for (size_t i = 0; i < day_label_count; i++) free(day_labels[i]);
    free(day_labels);
    day_labels = NULL;
    day_label_count = 0;
}

/* A capital at the start of a line ("all day" -> "All day"). The week line stays lowercase:
 * in computer braille a capital adds dot 7, which is the "has appointments" mark. */
static void cap_first(char *s) {
    if (s && *s >= 'a' && *s <= 'z') *s = (char)(*s - 'a' + 'A');
}

static char *label_dup(const char *fmt, const char *a, const char *b) {
    size_t need = strlen(fmt) + strlen(a) + strlen(b) + 1;
    char *s = malloc(need);
    if (s) snprintf(s, need, fmt, a, b);
    return s;
}

/* Rebuilds the day list. FOCUS_ID, when not 0, puts the cursor on that appointment. */
/* Orders a day's appointments, own and outside together: all-day first, then by time. */
static int by_time(const void *a, const void *b) {
    const Appointment *x = *(Appointment *const *)a, *y = *(Appointment *const *)b;
    if (x->minute != y->minute) return x->minute < y->minute ? -1 : 1;
    return x->source < y->source ? -1 : x->source > y->source;
}

static void refresh_day(uint32_t focus_id) {
    if (!day_open) return;
    size_t own = cal_list_day(&view, open_day, NULL, 0), outside = cal_list_day(&ext, open_day, NULL, 0);
    size_t total = own + outside;
    Appointment **list = calloc(total ? total : 1, sizeof *list);
    BrtRow *rows = calloc(total + 2, sizeof *rows);
    char **labels = calloc(total + 2, sizeof *labels);
    if (!list || !rows || !labels) { free(list); free(rows); free(labels); return; }
    cal_list_day(&view, open_day, list, own);
    cal_list_day(&ext, open_day, list + own, outside);
    qsort(list, total, sizeof *list, by_time);

    char date[64], header[128];
    cal_format_date_long(open_day, date, sizeof date);
    snprintf(header, sizeof header, "%s%s, %zu appointment%s", open_day == today ? "today, " : "",
             date, total, total == 1 ? "" : "s");
    cap_first(header);
    size_t n = 0, focus_index = 0;
    labels[n] = label_dup("%s%s", header, "");
    rows[n].id = ROW_HEADER;
    rows[n].label = labels[n] ? labels[n] : "";
    n++;
    for (size_t i = 0; i < total; i++) {
        char when[32];
        cal_format_time(list[i]->minute, settings.clock24, when, sizeof when);
        const char *title = list[i]->title[0] ? list[i]->title : "untitled";
        if (list[i]->source) {
            /* "10:00 am Board meeting (DBSA outlook)" */
            char named[TITLE_MAX + 96];
            snprintf(named, sizeof named, "%s (%s)", title, source_label(list[i]->source));
            labels[n] = label_dup("%s %s", when, named);
            rows[n].id = ROW_EXT + list[i]->id;
        } else {
            labels[n] = label_dup("%s %s", when, title);
            rows[n].id = ROW_APPT + list[i]->id;
        }
        cap_first(labels[n]);
        rows[n].label = labels[n] ? labels[n] : "";
        if (!list[i]->source && list[i]->series == focus_id) focus_index = n;
        n++;
    }
    labels[n] = NULL;
    rows[n].id = ROW_NEW;
    rows[n].label = "New appointment";
    n++;

    if (bread_app_rows(app, SCREEN_DAY, rows, n) < 0)
        fprintf(stderr, "braille calendar: rows: %s\n", bread_app_error());
    else if (focus_id && focus_index)
        bread_app_cursor(app, SCREEN_DAY, focus_index);
    free_day_labels();
    day_labels = labels;
    day_label_count = n;
    free(list);
    free(rows);
}

static void open_day_view(long day) {
    ensure_window(day);
    if (day_open) bread_app_pop(app, SCREEN_DAY);
    if (bread_app_push(app, SCREEN_DAY, 0) < 0) {
        fprintf(stderr, "braille calendar: push day: %s\n", bread_app_error());
        return;
    }
    day_open = 1;
    open_day = day;
    sel_day = day;
    week_start = cal_week_start(day, settings.monday_first);
    refresh_day(0);
}

/* ---------------------------------------------------------------- appointment form */

/* "december 5 2026": reads naturally in contracted braille, and cal_parse_date reads it back. */
static void form_date(long day, char *out, size_t size) {
    CivilDate c = cal_civil_from_days(day);
    snprintf(out, size, "%s %d %d", cal_month_names[c.month], c.day, c.year);
}

static void open_form(uint32_t id, const FormValues *values) {
    form_screen = form_screen == SCREEN_FORM_A ? SCREEN_FORM_B : SCREEN_FORM_A;
    editing_id = id;
    if (bread_app_form(app, form_screen, id ? "Edit appointment" : "New appointment",
                       BREAD_TEXT_SAVE, BREAD_TEXT_CANCEL) < 0) {
        fprintf(stderr, "braille calendar: form: %s\n", bread_app_error());
        form_screen = 0;
        return;
    }
    bread_app_add_text(app, form_screen, FIELD_TITLE, "Title", values->title, 0);
    /* No forced grade: the fields use the reader's own braille settings (UEB grade 2 or
     * whatever is chosen), and the firmware hands back plain text for the parsers. */
    bread_app_add_text(app, form_screen, FIELD_TIME, "Time, such as 9:30 am, blank for all day",
                       values->time, 0);
    bread_app_add_text(app, form_screen, FIELD_DATE, "Date, such as december 25 or tomorrow",
                       values->date, 0);
    bread_app_add_text(app, form_screen, FIELD_NOTE, "Note", values->note, 0);
    static const char *const repeats[REPEAT_KINDS] = {
        "Never", "Every day", "Every weekday, Monday to Friday", "Every week", "Every 2 weeks",
        "Every month on the same date", "Every month on the same weekday, such as the 2nd Tuesday",
        "Every year", "Every week on chosen days"};
    bread_app_add_choice(app, form_screen, FIELD_REPEAT, "Repeat", repeats, REPEAT_KINDS,
                         (size_t)values->repeat);
    bread_app_add_text(app, form_screen, FIELD_DAYS,
                       "Days, for every week on chosen days: such as tuesday and thursday", values->days, 0);
    bread_app_add_text(app, form_screen, FIELD_ENDS,
                       "Ends, if it repeats: blank for never, a date such as december 31, or a number of times such as 10",
                       values->ends, 0);
}

static void open_new_form(long day) {
    static FormValues v;
    memset(&v, 0, sizeof v);
    split_series = 0;
    form_date(day, v.date, sizeof v.date);
    open_form(0, &v);
}

static void open_edit_form(uint32_t id) {
    Appointment *a = cal_find(&cal, id);
    if (!a) return;
    static FormValues v;
    memset(&v, 0, sizeof v);
    snprintf(v.title, sizeof v.title, "%s", a->title);
    if (a->minute != ALL_DAY) cal_format_time(a->minute, settings.clock24, v.time, sizeof v.time);
    form_date(a->day, v.date, sizeof v.date);
    snprintf(v.note, sizeof v.note, "%s", a->note);
    v.repeat = a->repeat;
    size_t used = 0;
    for (int k = 0; k < 7; k++) {
        int i = (k + 1) % 7;   /* monday first */
        if (a->repeat != REPEAT_WEEKLY_DAYS || !((a->days >> i) & 1)) continue;
        int w = snprintf(v.days + used, sizeof v.days - used, "%s%s", used ? " " : "", cal_weekday_names[i]);
        if (w > 0) used += (size_t)w;
    }
    if (a->until) form_date(a->until, v.ends, sizeof v.ends);
    else if (a->count) snprintf(v.ends, sizeof v.ends, "%d", a->count);
    split_series = 0;
    open_form(id, &v);
}

/* Changes one occurrence of a repeating appointment: a new appointment on its own, and the day left
 * out of the series, when the form is saved. */
static void open_edit_one(uint32_t series, long day) {
    Appointment *a = cal_find(&cal, series);
    if (!a) return;
    static FormValues v;
    memset(&v, 0, sizeof v);
    snprintf(v.title, sizeof v.title, "%s", a->title);
    if (a->minute != ALL_DAY) cal_format_time(a->minute, settings.clock24, v.time, sizeof v.time);
    form_date(day, v.date, sizeof v.date);
    snprintf(v.note, sizeof v.note, "%s", a->note);
    open_form(0, &v);
    split_series = series;
    split_day = day;
}

static void read_field(uint32_t screen, uint32_t field, char *out) {
    if (bread_app_text_value(app, screen, field, out, FIELD_BUFFER) < 0) out[0] = 0;
}

static void form_answered(uint32_t screen) {
    static FormValues v;
    read_field(screen, FIELD_TITLE, v.title);
    read_field(screen, FIELD_TIME, v.time);
    read_field(screen, FIELD_DATE, v.date);
    read_field(screen, FIELD_NOTE, v.note);
    read_field(screen, FIELD_ENDS, v.ends);
    read_field(screen, FIELD_DAYS, v.days);
    v.repeat = bread_app_choice_value(app, screen, FIELD_REPEAT);
    if (v.repeat < 0 || v.repeat >= REPEAT_KINDS) v.repeat = REPEAT_NEVER;
    form_screen = 0;

    int minute;
    long day;
    const char *problem = NULL;
    const char *t = v.title;
    while (*t == ' ') t++;
    if (!*t) problem = "The title is empty.";
    else if (cal_parse_time(v.time, &minute) < 0) problem = "Time not understood. Try 9:30 am, 2pm or 14:30.";
    else if (cal_parse_date(v.date, today, &day) < 0)
        problem = "Date not understood. Try december 25, tomorrow, friday or 12/25/2026.";
    /* Ends: blank, a number of times, or a date no earlier than the first. */
    long until = 0;
    int count = 0, days = 0;
    if (!problem && v.repeat == REPEAT_WEEKLY_DAYS) {
        days = cal_parse_days(v.days);
        if (days <= 0) problem = "Type the days in Days, such as tuesday and thursday.";
    }
    if (!problem && v.repeat) {
        const char *e = v.ends;
        while (*e == ' ') e++;
        int digits = *e != 0;
        for (const char *q = e; *q && *q != ' '; q++) digits &= *q >= '0' && *q <= '9';
        if (!*e) {
        } else if (digits) {
            count = atoi(e);
            if (count < 1 || count > 999) problem = "The number of times should be from 1 to 999.";
        } else if (cal_parse_date(e, today, &until) < 0) {
            problem = "End not understood. Leave it blank, or type a date such as december 31, or a number such as 10.";
        } else if (until < day) {
            problem = "The end date is before the first one.";
        }
    }
    if (problem) {
        /* Show the form again as the user left it, with the message over it. */
        open_form(editing_id, &v);
        bread_app_message(app, SCREEN_MESSAGE, problem, 0, FEEDBACK_ERROR);
        return;
    }
    if (cal_parse_time(v.time, &minute) == 1) minute = ALL_DAY;

    uint32_t id = editing_id;
    if (id) {
        if (cal_update(&cal, id, day, minute, v.title, v.note) < 0) return;
    } else if (!(id = cal_add(&cal, day, minute, v.title, v.note))) {
        bread_app_message(app, SCREEN_MESSAGE, "Out of memory.", 0, FEEDBACK_ERROR);
        return;
    }
    cal_set_repeat(&cal, id, v.repeat, days, until, count);
    if (split_series) {
        cal_add_exdate(&cal, split_series, split_day);   /* the one changed, out of its series */
        Appointment *series = cal_find(&cal, split_series), *one = cal_find(&cal, id);
        if (series && one) {
            if (!series->uid) series->uid = cal_new_uid(&cal);
            one->from = series->uid;                     /* remembered, for deleting the series */
        }
        split_series = 0;
    }
    if (save_calendar() < 0) return;
    refresh_day(id);
    if (day_open && day == open_day) {
        bread_app_toast(app, "Saved", 0, 0);
    } else {
        char date[64], text[96];
        cal_format_date_long(day, date, sizeof date);
        snprintf(text, sizeof text, "Saved on %s", date);
        bread_app_toast(app, text, 0, 0);
    }
}

/* ---------------------------------------------------------------- appointment menu */

/* VIEW_ID: an occurrence in VIEW. */
static void open_appt_menu(uint32_t view_id) {
    Appointment *o = cal_find(&view, view_id);
    Appointment *a = o ? cal_find(&cal, o->series) : NULL;
    if (!a) return;
    menu_series = a->id;
    menu_day = o->day;
    menu_repeating = a->repeat != REPEAT_NEVER;
    static const BrtRow rows[] = {{MENU_EDIT, "Edit"}, {MENU_DELETE, "Delete"}, {MENU_DETAILS, "Details"}};
    bread_app_ask_choice(app, SCREEN_APPT_MENU, rows, 3, 0);
}

static void show_details(uint32_t id, long day) {
    Appointment *a = cal_find(&cal, id);
    if (!a) return;
    char date[64], when[32], text[TITLE_MAX + NOTE_MAX + 400];
    cal_format_date_long(day, date, sizeof date);
    cal_format_time(a->minute, settings.clock24, when, sizeof when);
    cap_first(date);
    cap_first(when);
    char repeats[160] = "";
    if (a->repeat) {
        char how[96], end[80] = "";
        cal_repeat_text(a->repeat, a->days, a->day, how, sizeof how);
        if (a->until) {
            char u[64];
            cal_format_date_long(a->until, u, sizeof u);
            snprintf(end, sizeof end, ", until %s", u);
        } else if (a->count) {
            snprintf(end, sizeof end, ", %d times", a->count);
        }
        snprintf(repeats, sizeof repeats, "\nRepeats %s%s.", how, end);
    }
    snprintf(text, sizeof text, "%s\n%s\n%s\n%s%s%s", a->title[0] ? a->title : "Untitled", date, when,
             a->note[0] ? "Note: " : "No note", a->note, repeats);
    bread_app_document(app, SCREEN_DETAILS, text);
}

/* An outside calendar's appointment: its details, read only. */
static void show_outside(uint32_t id) {
    Appointment *a = cal_find(&ext, id);
    if (!a) return;
    char date[64], when[32], text[TITLE_MAX + NOTE_MAX + 320];
    cal_format_date_long(a->day, date, sizeof date);
    cal_format_time(a->minute, settings.clock24, when, sizeof when);
    cap_first(date);
    cap_first(when);
    snprintf(text, sizeof text, "%s\n%s\n%s\n%s%sFrom %s. Read only: change it in that calendar.",
             a->title[0] ? a->title : "Untitled", date, when, a->note, a->note[0] ? "\n" : "",
             source_label(a->source));
    bread_app_document(app, SCREEN_DETAILS, text);
}

static void ask_delete(const Appointment *a, int series) {
    char question[TITLE_MAX + 32];
    snprintf(question, sizeof question, series ? "Delete every %s?" : "Delete %s?", a->title[0] ? a->title : "untitled");
    bread_app_ask(app, SCREEN_CONFIRM_DELETE, question, BREAD_TEXT_DELETE, BREAD_TEXT_CANCEL, 0);
}

static void appt_menu_answered(uint32_t choice) {
    Appointment *a = cal_find(&cal, menu_series);
    if (!a) return;
    if ((choice == MENU_EDIT || choice == MENU_DELETE) && menu_repeating) {
        menu_action = (int)choice;
        static const BrtRow scope[] = {{SCOPE_ONE, "Just this one"}, {SCOPE_ALL, "The whole series"}};
        bread_app_ask_choice(app, SCREEN_SCOPE, scope, 2, 0);
    } else if (choice == MENU_EDIT) {
        open_edit_form(menu_series);
    } else if (choice == MENU_DELETE) {
        ask_delete(a, 0);
    } else if (choice == MENU_DETAILS) {
        show_details(menu_series, menu_day);
    }
}

static void scope_answered(uint32_t scope) {
    Appointment *a = cal_find(&cal, menu_series);
    if (!a) return;
    if (menu_action == MENU_EDIT) {
        if (scope == SCOPE_ONE) open_edit_one(menu_series, menu_day);
        else open_edit_form(menu_series);
    } else if (menu_action == MENU_DELETE) {
        if (scope == SCOPE_ALL) { ask_delete(a, 1); return; }
        if (cal_add_exdate(&cal, menu_series, menu_day) == 0 && save_calendar() == 0) {
            refresh_day(0);
            bread_app_toast(app, "Deleted this one", 0, 0);
        }
    }
}

/* ---------------------------------------------------------------- week view */

static void toast(const char *text) { bread_app_toast(app, text, 0, 0); }

static void show_week_summary(void) {
    char text[512];
    cal_week_speech(&view, &ext, week_start, today, text, sizeof text);
    bread_app_message(app, SCREEN_MESSAGE, text, 0, 0);
}

/* Selects DAY: the week line shows its week, and Enter opens it. ANNOUNCE shows (and speaks) the
 * date and its appointments, since the week line has no room to mark which day is selected. */
static void select_day(long day, int announce) {
    ensure_window(day);
    sel_day = day;
    week_start = cal_week_start(day, settings.monday_first);
    if (!announce) return;
    char date[64], text[128];
    cal_format_date_long(day, date, sizeof date);
    size_t count = cal_count_on(&view, day) + cal_count_on(&ext, day);
    snprintf(text, sizeof text, "%s%s, %zu appointment%s", day == today ? "Today, " : "", date, count,
             count == 1 ? "" : "s");
    if (day != today && text[0] >= 'a' && text[0] <= 'z') text[0] = (char)(text[0] - 'a' + 'A');
    toast(text);
}

static void go_to_this_week(void) { select_day(today, 0); }

/* The movement chords (issue #1), as key codes: Space (0xF800) with dots, bit n-1 for dot n. */
static const struct { uint32_t code; int count; char unit; } moves[] = {
    {0xF804, -1, 'd'}, {0xF820, 1, 'd'},    /* Space+3, Space+6: a day */
    {0xF802, -1, 'w'}, {0xF810, 1, 'w'},    /* Space+2, Space+5: a week */
    {0xF805, -1, 'm'}, {0xF828, 1, 'm'},    /* Space+1-3, Space+4-6: a month */
    {0xF807, -1, 'y'}, {0xF838, 1, 'y'},    /* Space+1-2-3, Space+4-5-6: a year */
};

/* A movement chord: 1 when CODE is one and the selection moved. */
static int handle_move(uint32_t code) {
    code &= ~(uint32_t)0x2010000;   /* the firmware's 0x10000 and NLS "fake space" bits */
    for (size_t i = 0; i < sizeof moves / sizeof *moves; i++)
        if (moves[i].code == code) {
            select_day(cal_move(sel_day, moves[i].count, moves[i].unit), 1);
            return 1;
        }
    return 0;
}

/* Logs which movement chords the firmware keeps for itself (never delivered) or resolves to
 * commands, once at startup, to find free chords on other models. */
static void log_move_keys(void) {
    static const char *const contexts[] = {"PlatformBaseApp", "BaseApp", "baker", "Container", "Prompt"};
    for (size_t i = 0; i < sizeof moves / sizeof *moves; i++)
        for (size_t c = 0; c < sizeof contexts / sizeof *contexts; c++) {
            char name[64];
            if (bread_app_key_command(app, moves[i].code, contexts[c], name, sizeof name) == 1)
                fprintf(stderr, "braille calendar: key %#x is %s in %s\n", (unsigned)moves[i].code,
                        name, contexts[c]);
        }
}

static void goto_answered(void) {
    char text[FIELD_BUFFER];
    long day;
    if (bread_app_value_text(app, SCREEN_GOTO, text, sizeof text) < 0) return;
    /* Relative dates ("f2w", "next month") count from the selected day; others ("tomorrow",
     * "friday", "december 25") from today. */
    if (cal_parse_relative(text, sel_day, &day) < 0 && cal_parse_date(text, today, &day) < 0) {
        bread_app_message(app, SCREEN_MESSAGE, "Date not understood. Try december 25, tomorrow, f2w, next month or 12/25/2026.",
                          0, FEEDBACK_ERROR);
        return;
    }
    open_day_view(day);
}

static void handle_week_input(const BrtInput *in) {
    switch (in->kind) {
    case BRT_INPUT_ROUTE: {
        int d = cal_route_to_day(in->value);
        if (d < 0) bread_app_feedback(app, FEEDBACK_INVALID);
        else open_day_view(week_start + d);
        break;
    }
    case BRT_INPUT_RAW:
        /* A chord the firmware leaves unresolved (with BRT_RAW_TERMINAL). */
        if (!handle_move(in->value)) bread_app_feedback(app, FEEDBACK_INVALID);
        break;
    case BRT_INPUT_COMMAND:
        /* A movement chord the firmware resolved to a command (such as Space+2 as pan left)
         * keeps its code: the chord wins, so its meaning is the same on every model. */
        if (in->command != BRT_COMMAND_BACK && handle_move(in->value)) break;
        switch (in->command) {
        case BRT_COMMAND_BACK: bread_app_home(app); break;
        case BRT_COMMAND_PREVIOUS: case BRT_COMMAND_PAN_LEFT: select_day(sel_day - 7, 0); break;
        case BRT_COMMAND_NEXT: case BRT_COMMAND_PAN_RIGHT: select_day(sel_day + 7, 0); break;
        case BRT_COMMAND_FIRST: case BRT_COMMAND_LAST: go_to_this_week(); break;
        case BRT_COMMAND_SELECT: open_day_view(sel_day); break;
        default: break;
        }
        break;
    case BRT_INPUT_TEXT: {
        uint32_t c = in->value;
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        switch (c) {
        case 't': select_day(today, 1); break;
        case 'n': open_new_form(sel_day); break;
        case 'g':
            bread_app_value(app, SCREEN_GOTO, "Go to date, such as december 25, friday, f2w or b1y", "",
                            BREAD_TEXT_OK, BREAD_TEXT_CANCEL, 0);
            break;
        case 's': show_week_summary(); break;
        case 'd':
            settings.show_names = !settings.show_names;
            save_settings();
            toast(settings.show_names ? "Weekday names" : "Dates");
            break;
        case 'm': {
            settings.monday_first = !settings.monday_first;
            select_day(sel_day, 0);
            save_settings();
            toast(settings.monday_first ? "Weeks start on monday" : "Weeks start on sunday");
            break;
        }
        case 'c':
            settings.clock24 = !settings.clock24;
            save_settings();
            toast(settings.clock24 ? "24 hour times" : "12 hour times");
            break;
        case 'r': start_fetch(1); break;
        case 'z': open_zone_choice(); break;
        case 'h': case '?': bread_app_document(app, SCREEN_HELP, help_text); break;
        case ' ': break;
        default: bread_app_feedback(app, FEEDBACK_INVALID); break;
        }
        break;
    }
    default: break;
    }
}

static void draw_week(void) {
    BrtState state;
    if (bread_app_state(app, &state) || !state.focused || !state.surface_current || state.current != 0)
        return;
    char line[WEEK_CELLS + 1], text[64], speech[512];
    uint8_t dots[64] = {0};
    cal_week_line(&view, &ext, week_start, today, settings.show_names, line, dots);
    if (cells >= 40) {
        /* A 40-cell display has room for the month and year after the week. */
        CivilDate mid = cal_civil_from_days(week_start + 3);
        snprintf(text, sizeof text, "%s  %.3s %d", line, cal_month_names[mid.month], mid.year);
    } else {
        snprintf(text, sizeof text, "%s", line);
    }
    cal_week_speech(&view, &ext, week_start, today, speech, sizeof speech);
    BreadAppFrame frame = {
        .text = text, .speech_text = speech, .computer = 1,
        .context = (unsigned long)week_start, .dots = dots,
    };
    size_t extent, occupied;
    bread_app_present(app, &frame, &extent, &occupied);
}

/* ---------------------------------------------------------------- events */

static void handle_event(const BreadEvent *e) {
    switch (e->kind) {
    case BREAD_EVENT_ACTIVATED:
        if (e->screen != SCREEN_DAY) break;
        if (e->row == ROW_NEW) open_new_form(open_day);
        else if (e->row >= ROW_EXT) show_outside(e->row - ROW_EXT);
        else if (e->row >= ROW_APPT) open_appt_menu(e->row - ROW_APPT);
        else bread_app_feedback(app, FEEDBACK_INVALID);
        break;
    case BREAD_EVENT_MENU:
        if (e->screen != SCREEN_DAY) break;
        if (e->row >= ROW_EXT) show_outside(e->row - ROW_EXT);
        else if (e->row >= ROW_APPT) open_appt_menu(e->row - ROW_APPT);
        else open_new_form(open_day);
        break;
    case BREAD_EVENT_ANSWERED:
        if (e->screen == SCREEN_FORM_A || e->screen == SCREEN_FORM_B) {
            if (e->screen == form_screen) {
                if (e->value == 1) form_answered(e->screen);
                else { form_screen = 0; split_series = 0; }
            }
        } else if (e->screen == SCREEN_APPT_MENU) {
            appt_menu_answered(e->row);
        } else if (e->screen == SCREEN_SCOPE) {
            scope_answered(e->row);
        } else if (e->screen == SCREEN_ALSO) {
            /* Yes: those too; No: the series only. (Exit deletes nothing.) */
            size_t also = e->value == 1 ? cal_remove_from(&cal, also_uid) : 0;
            if (cal_remove(&cal, menu_series) == 0 && save_calendar() == 0) {
                refresh_day(0);
                char text[64];
                if (also) snprintf(text, sizeof text, "Deleted the series and %zu more", also);
                else snprintf(text, sizeof text, "Deleted the series");
                bread_app_toast(app, text, 0, 0);
            }
        } else if (e->screen == SCREEN_CONFIRM_DELETE && e->value == 1) {
            Appointment *a = cal_find(&cal, menu_series);
            size_t changed = a && a->repeat ? cal_count_from(&cal, a->uid) : 0;
            if (changed) {
                char question[96];
                also_uid = a->uid;
                snprintf(question, sizeof question, "Also delete the %zu you changed on %s own?", changed,
                         changed == 1 ? "its" : "their");
                bread_app_ask(app, SCREEN_ALSO, question, BREAD_TEXT_YES, BREAD_TEXT_NO, 0);
            } else if (cal_remove(&cal, menu_series) == 0 && save_calendar() == 0) {
                refresh_day(0);
                toast("Deleted");
            }
        } else if (e->screen == SCREEN_ZONE && e->row >= 1 && e->row <= ZONE_COUNT) {
            snprintf(settings.zone, sizeof settings.zone, "%s", zones[e->row - 1].zone);
            settings.zone_asked = 1;
            save_settings();
            apply_zone();
            today = cal_today();
            set_window(sel_day);
            rebuild_view();
            load_feeds();
            refresh_day(0);
            char text[96];
            snprintf(text, sizeof text, "Time zone: %s", zones[e->row - 1].label);
            toast(text);
        } else if (e->screen == SCREEN_GOTO && e->value == 1) {
            goto_answered();
        }
        break;
    case BREAD_EVENT_CLOSED:
        if (e->screen == SCREEN_DAY) { day_open = 0; free_day_labels(); }
        else if (e->screen == form_screen) form_screen = 0;
        break;
    default: break;
    }
}

/* ---------------------------------------------------------------- main */

static void on_signal(int sig) { (void)sig; stopping = 1; }

static int close_app(void) {
    free_day_labels();
    while (bread_app_close(app) == 1) {
        BrtInput ignored;
        bread_app_poll(app, 10, &ignored);
    }
    cal_free(&cal);
    cal_free(&ext);
    cal_free(&view);
    return 0;
}

int main(int argc, char **argv) {
    if (bread_app_abi_version() != BREAD_APP_ABI_VERSION) {
        fputs("braille calendar: unsupported Bread app ABI\n", stderr);
        return 3;
    }
    if (argc == 2 && !strcmp(argv[1], "--probe")) return bread_app_probe() ? 0 : 3;
    if (argc > 2 || (argc == 2 && strcmp(argv[1], "--daemon"))) {
        fputs("usage: braille-calendar [--daemon|--probe]\n", stderr);
        return 2;
    }
    if (argc == 2) {
        pid_t child = fork();
        if (child < 0) return 2;
        if (child) return 0;
        if (setsid() < 0) return 2;
        int log = open(LOG_PATH, O_WRONLY | O_CREAT | O_APPEND, 0600), null = open("/dev/null", O_RDWR);
        if (null >= 0) { dup2(null, 0); dup2(null, 1); if (null > 2) close(null); }
        if (log >= 0) { dup2(log, 2); if (log > 2) close(log); }
    }
    int lock = open(LOCK_PATH, O_CREAT | O_RDWR | O_CLOEXEC, 0600);
    if (lock < 0 || flock(lock, LOCK_EX | LOCK_NB)) {
        fputs("braille calendar: already running\n", stderr);
        return 1;
    }

    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_signal;     /* no SA_RESTART, so a signal ends bread_app_poll's wait */
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGHUP, &sa, NULL);

    const char *dir = getenv("BRAILLE_CALENDAR_DIR");
    if (!dir || !*dir) dir = DEFAULT_DIR;
    if (make_dirs(dir) < 0) fprintf(stderr, "braille calendar: cannot create %s: %s\n", dir, strerror(errno));
    snprintf(cal_path, sizeof cal_path, "%s/appointments.tsv", dir);
    snprintf(feeds_dir, sizeof feeds_dir, "%s/feeds", dir);
    snprintf(settings_path, sizeof settings_path, "%s/settings", dir);
    cal_init(&cal);
    cal_init(&ext);
    cal_init(&view);
    if (cal_load(&cal, cal_path) < 0)
        fprintf(stderr, "braille calendar: reading %s failed: %s\n", cal_path, strerror(errno));
    load_settings();
    apply_zone();
    fprintf(stderr, "braille calendar: time zone %s\n", settings.zone[0] ? zone_label(settings.zone) : "not chosen (UTC)");

    cells = bread_app_cells();
    if (cells != 20 && cells != 40) return 4;
    BreadAppOptions options = {APP_NAME, SERVICE, 0, (size_t)cells, 0};
    app = bread_app_open(&options);
    if (!app) {
        fprintf(stderr, "braille calendar: %s\n", bread_app_error());
        return 3;
    }

    today = cal_today();
    set_window(today);
    rebuild_view();
    go_to_this_week();
    log_move_keys();
    /* The outside calendars as last downloaded, at once; then a fresh download. */
    load_sources();
    if (source_count && !settings.zone[0] && !settings.zone_asked) {
        /* Outside calendars need the time zone, which Linux here doesn't know: ask once. */
        settings.zone_asked = 1;
        save_settings();
        open_zone_choice();   /* under the message, which shows first */
        bread_app_message(app, SCREEN_MESSAGE, "Choose your time zone, for your outside calendars. Press z later to change it.", 0, 0);
    }
    load_feeds();
    start_fetch(0);
    while (!stopping) {
        if (bread_app_surface(app, 1, BRT_CAN_BACK | BRT_RAW_TERMINAL) < 0) break;
        BrtInput in;
        /* Wake at least once a minute so "today" moves on at midnight, and every second while
         * calendars download, to notice when they finish. */
        int ready = bread_app_poll(app, fetch_pid ? 1000 : 60000, &in);
        if (ready < 0 || stopping) break;
        if (ready == 1 && in.kind != BRT_INPUT_STATE) handle_week_input(&in);
        BreadEvent e;
        while (bread_app_event(app, &e) == 1) handle_event(&e);
        check_fetch();
        long now = cal_today();
        if (now != today) {
            int was_today = sel_day == today;   /* the selection follows today past midnight */
            today = now;
            if (was_today && !day_open) go_to_this_week();
            set_window(sel_day);                 /* the days held move on */
            rebuild_view();
            load_feeds();
            refresh_day(0);
        }
        if (time(NULL) - last_fetch >= REFRESH_SECONDS) start_fetch(0);
        draw_week();
    }
    if (fetch_pid) { kill(fetch_pid, SIGTERM); waitpid(fetch_pid, NULL, 0); }
    return close_app();
}
