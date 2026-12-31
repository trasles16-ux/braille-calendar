/* Reads iCalendar (.ics) text, as Outlook and Google publish calendars, into a Calendar.
 * No Bread SDK dependency, so it can be tested on any host.
 *
 * Supported: VEVENT with DTSTART/DTEND (UTC, TZID with its VTIMEZONE, floating, all-day dates),
 * SUMMARY, LOCATION, STATUS:CANCELLED; RRULE with FREQ DAILY/WEEKLY/MONTHLY/YEARLY, INTERVAL,
 * COUNT, UNTIL, BYDAY (also nth, as 2TU or -1FR), BYMONTHDAY, BYMONTH and WKST; EXDATE; and
 * RECURRENCE-ID overrides (a moved or cancelled occurrence of a series). Times end up in the
 * device's local time (localtime_r). All-day events spanning several days appear on each. */
#ifndef BRAILLE_CALENDAR_ICS_H
#define BRAILLE_CALENDAR_ICS_H
#include "calendar.h"

/* Adds the occurrences that fall on local days FROM..TO (inclusive) to CAL, marked with SOURCE,
 * unsorted (call cal_sort after). Returns the number added, or -1 when TEXT isn't a calendar. */
int ics_load(Calendar *cal, const char *text, size_t len, uint8_t source, long from, long to);

/* Your own appointments as occurrences on days FROM..TO, appended to OUT (unsorted): a repeating
 * one once for each day it falls on, without the days left out. Each occurrence's SERIES is the
 * appointment's id. Returns the number added. */
int ics_expand(const Calendar *own, Calendar *out, long from, long to);

#endif
