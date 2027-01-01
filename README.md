# Braille Calendar

A calendar for HumanWare braille displays unlocked with
[Leaven](https://git.librebraille.org/LibreBraille/leaven): Braille Reader 2.6 firmware
(such as the BrailleOne, Brailliant BI 20X and 40X, and APH Chameleon 20 and
Mantis Q40), and the NLS eReader 3.0.1 and 3.1. It shows a whole week on one
20-cell line. Press a routing key over a day to open it, read that day's
appointments, and add, edit or delete them.

Tested on a HumanWare BrailleOne with Braille Reader 2.6. It should work on the
other models listed, but they haven't been tested yet; reports are welcome in
the [issues](https://github.com/trasles16-ux/braille-calendar/issues).

## The week line

Each day takes 2 cells, followed by 1 blank cell, so 7 days fill exactly 20
cells. A week starting Sunday November 29 reads:

```
29 30  1  2  3  4  5
```

The line is in computer braille, so each digit is one cell with no number
sign. Single-digit dates have a blank cell in front of them, so every day
stays in the same place.

- Dot 8 under a day: today.
- Dot 7 under a day: it has appointments.
- Both dots: today, with appointments.

Press `d` to swap the dates for weekday names instead: `su mo tu we th fr sa`.

Routing keys: the 3 keys over a day (its 2 cells and the blank after it)
all open that day. On a 40-cell display the month and year come after the
week, and the routing keys past cell 20 do nothing.

## Keys in the week view

- Routing key over a day: open that day.
- Space+dot 3, or Space+dot 6: the day before, or after.
- Space+dot 2, or Space+dot 5: the week before, or after.
- Space+dots 1-3, or Space+dots 4-6: the month before, or after.
- Space+dots 1-2-3, or Space+dots 4-5-6: the year before, or after.
- Pan left, or previous: the week before.
- Pan right, or next: the week after.
- Enter, or dot 8: open the selected day.
- `t`: select today.
- `n`: new appointment on the selected day.
- `g`: go to a date, such as `december 25`, `friday`, `f2w` or `next month`.
- `s`: summary of the week (which days have appointments).
- `r`: update the outside calendars now.
- `z`: choose your time zone, used for the outside calendars' times.
- `a`: reminders: test a reminder (its sound and vibration, to set the volume), the default reminder, and whether outside calendars remind.
- `d`: dates or weekday names.
- `m`: start weeks on Monday or on Sunday.
- `c`: 12-hour or 24-hour times.
- `h`: help.
- Exit (Space+e): back to the main menu. The calendar remembers where you were.

One day is selected, today at first, and Enter opens it. The week line has no
room to mark it, so each move shows the selected date and its number of
appointments for a moment, such as `Tuesday december 8 2026, 2 appointments`.
The week line follows the selection.

With speech on, the display also reads the week aloud each time it changes.

## The day view

When you open a day, you get a list in the display's own style:

1. The date and how many appointments there are, such as
   `Today, saturday december 5 2026, 2 appointments`.
2. Each appointment in time order, such as `9:30 am dentist`. All-day
   appointments come first.
3. `New appointment`.

Press Enter on `New appointment` to open a form with title, time, date, note,
repeat and ends fields. Press Enter, or the menu key, on an appointment to
edit or delete it, or read its details. Exit takes you back to the week.

### Repeating appointments

In the form, **Repeat** can be never, every day, every weekday (Monday to
Friday), every week, every 2 weeks, every month on the same date (such as the
15th), every month on the same weekday (such as the 2nd Tuesday, or the last
Friday), every year, or every week on chosen days. For chosen days, type them
in **Days**, such as `tuesday and thursday` or `mon wed fri`. **Ends** is blank
for never, a date such as
`december 31` or `31 december`, or a number of times such as `10`.

Editing or deleting a repeating appointment asks whether you mean **just this
one** or **the whole series**. Changing just this one makes it an appointment
of its own and leaves its day out of the series. Deleting the whole series then
asks whether to delete the ones you changed on their own too. Editing the whole
series shows the series' first date. An appointment's details say how it
repeats.

Everything you type uses your own braille settings, such as UEB Grade 2.
Only the week line is in computer braille, so that 7 days fit in 20 cells.

Times can be typed as `9:30 am`, `930p`, `2pm`, `14:30`, `noon` or
`midnight`. Leave the time blank for an all-day appointment.

Dates can be typed as `today`, `tomorrow`, `friday`, `next friday`,
`december 25`, `dec 25th 2026`, `25 december`, or `12/25/2026`. Without a
year, a date that has already passed means next year, so `jan 5` typed in
December is next January. To move an appointment to another day, edit its
date.

In go to date (`g`), you can also move forward or back from the selected day:
`f2w` is forward 2 weeks and `b1y` back 1 year, with `d` for days and `m` for
months (`+3d` and `-1m` work too). Or type it out: `in 3 days`, `2 weeks ago`,
`next month`, `last year`.

## Reminders

Each appointment has a **Reminder** in its form: the default, none, at the
time, 5, 10, 15 or 30 minutes before, 1 or 2 hours before, or 1 day before.
The default is 15 minutes before for an appointment with a time, and none for
an all-day one (an all-day reminder counts from 9:00 am). Press `a` to change
the default.

A reminder shows over whatever app is in front, from the display's
notification centre, with a sound and the vibration motor: choose **Snooze 5
minutes** or **Dismiss**. The sound follows the display's volume: press `a` and
choose **Test a reminder now** to hear it. Repeating appointments remind for each day, and the
appointments from outside calendars remind too (press `a` to turn that off).

The calendar starts when the display starts, so reminders come without opening
it first. They wake the display from sleep, but not when it is off: the display
can't switch itself on from off, so leave it on or asleep. A reminder missed by
up to 30 minutes, because the display was off, still shows when it starts
again.

## Outside calendars: Outlook, Google and others

Braille Calendar can show the appointments from your Outlook and Google
calendars, or any calendar that publishes an iCal (`.ics`) link. They appear
in the week and day views with the calendar's name in brackets, such as
`10:00 am Board meeting (Work)`, and count for dot 7. They are read only:
press Enter on one to read its details, and change it in Outlook or Google.

They update over Wi-Fi when the calendar opens, every half hour while it's
open, and when you press `r`. The last copy is kept, so they're still there
without Wi-Fi. Repeating appointments, deleted or moved occurrences, all-day
and multi-day events and time zones are all handled.

The display's Linux runs on UTC, and the firmware's clock keeps the time zone
you set as an offset of its own. The calendar reads that, so times match the
display's clock. Press `z` to choose a named time zone instead, which follows
daylight saving changes by itself.

### Getting the links

Each link is private: anyone who has it can read that calendar. Keep it like a
password, and if it leaks, reset it where you got it.

- **Outlook:** on outlook.com (a personal account) or outlook.office.com (work
  or school), open Settings, Calendar, Shared calendars. Under Publish a
  calendar, choose the calendar and **Can view all details**, then Publish, and
  copy the **ICS** link. A work account's organisation may have switched this
  off.
- **Google:** on calendar.google.com, open Settings, choose the calendar under
  Settings for my calendars, and under **Integrate calendar** copy the **Secret
  address in iCal format** (not the public address). Only the calendar's owner
  sees it.

### Putting them on the display

Make a text file with one calendar per line: a name, a colon, then the link.
The name is what the calendar shows in brackets. Lines without a link are
ignored.

```
Work: https://outlook.office365.com/owa/calendar/.../calendar.ics
Family: https://calendar.google.com/calendar/ical/.../basic.ics
```

Copy it to the display over SSH. On Windows, in Command Prompt (not
PowerShell), from the folder with the file:

```
ssh root@READER_IP "mkdir -p /opt/etc/braille-calendar && umask 077 && cat > /opt/etc/braille-calendar/calendars.txt" < calendars.txt
```

Then press `r` in the calendar. The file is kept where only the system can read
it, and run the same command again to change it. On a Mac or Linux computer, the
same command works in Terminal.

The calendar uses the time zone you set on the display's clock, and notices
within 10 seconds when you change it there. If it can't
find that, it asks for your time zone the first time it finds outside
calendars (press `z` to choose one yourself).

### Public holidays

Google publishes each country's public holidays as a calendar anyone can use.
Add it as one more line in the same file, for example for South Africa:

```
Public holidays: https://calendar.google.com/calendar/ical/en.sa%23holiday%40group.v.calendar.google.com/public/basic.ics
```

For another country, change `en.sa` in the link: `en.usa` (United States),
`en.uk` (United Kingdom), `en.irish`, `en.canadian`, `en.australian`,
`en.new_zealand`, `en.indian`, `en.german`, `en.french` or `en.zw`
(Zimbabwe). The holidays show as all-day appointments. Google includes some
observances that aren't days off, such as Mother's Day.

## Installing

You need [Leaven](https://git.librebraille.org/LibreBraille/leaven) on the display.

Braille Calendar is in the [Openbread](https://openbread.librebraille.org/)
feed. Install it from `package manager` on the display: `check for updates`,
then `browse packages`, `braille-calendar` and `install`. The steps below are
for installing a version by hand.

### Installing from a computer

1. Download `braille-calendar_<version>_armv7-3.2.ipk` from the
   [latest release](https://github.com/trasles16-ux/braille-calendar/releases/latest).
2. On the display, turn on SSH (Settings > developer options > ssh) and find
   its IP address, such as `192.168.1.42`, under Settings > WiFi > Status.
   The SSH password is `bread` unless you've changed it.
3. In a terminal, in the folder with the download, run these with your
   display's address in place of `READER_IP`, and the file's real name:

```
scp -O braille-calendar_0.7.3-1_armv7-3.2.ipk root@READER_IP:/tmp/
ssh root@READER_IP /opt/bin/opkg install /tmp/braille-calendar_0.7.3-1_armv7-3.2.ipk
ssh root@READER_IP /sbin/reboot
```

Run all three, in order. Restarting empties `/tmp`, so install before you
reboot. Commands given straight to `ssh` don't find `opkg` or `reboot` by
name, which is why they have full paths. If you log in first (`ssh
root@READER_IP`), plain `opkg` and `reboot` work.

The same steps upgrade an older version. Your appointments are kept.

If `scp` fails, copy it over SSH instead (on Windows, in Command Prompt, not
PowerShell):

```
ssh root@READER_IP "cat > /tmp/braille-calendar.ipk" < braille-calendar_0.7.3-1_armv7-3.2.ipk
ssh root@READER_IP /opt/bin/opkg install /tmp/braille-calendar.ipk
```

After the reboot, `calendar` is in the main menu, just before the clock.

To remove it: `ssh root@READER_IP /opt/bin/opkg remove braille-calendar`, then reboot.

## Where your appointments are kept

`/opt/var/lib/braille-calendar/appointments.tsv`, one per line:
date, time (`-` for all day), title and note, separated by tabs. It is a
plain text file, so you can back it up or edit it over SSH. Removing the
package leaves it in place. A factory reset erases it.

The outside calendars' links are in `/opt/etc/braille-calendar/calendars.txt`,
and their last downloads in `/opt/var/lib/braille-calendar/feeds/`.

Errors go to `/tmp/braille-calendar.log`.

## Building

Built on Linux (WSL or Docker is fine) with Debian's
`crossbuild-essential-armhf`, `make`, `python3`, and
[breadpkg](https://git.librebraille.org/LibreBraille/breadpkg) (Go 1.24):

```
breadpkg build .                       # dist/braille-calendar_<version>_armv7-3.2.ipk
sh build.sh path/to/bread-sdk out      # just the binary
```

Host tests for the calendar logic need no ARM tools:

```
cc -std=gnu11 -Wall -Wextra -Isource tests/test_calendar.c source/calendar.c -o test && ./test
cc -std=gnu11 -Wall -Wextra -Isource tests/test_ics.c source/ics.c source/calendar.c -o test_ics && ./test_ics
```

## Files

- `source/calendar.c`, `calendar.h`: dates, time parsing, storage and the week line, with no SDK
  dependency.
- `source/ics.c`, `ics.h`: reads iCalendar files (Outlook, Google), with repeating appointments
  and time zones, with no SDK dependency.
- `source/main.c`: the display, keys and screens, using the Bread SDK, and the downloads.
- `tests/test_calendar.c`, `tests/test_ics.c`: host tests.
- `build.sh`: cross-compiles against the Bread SDK.
- `package.yaml`: breadpkg recipe; registers the main-menu entry.

## Thanks

This app only exists because of the [LibreBraille](https://github.com/LibreBraille)
projects: [Leaven](https://git.librebraille.org/LibreBraille/leaven), which opens these
displays up; the [Bread SDK](https://git.librebraille.org/LibreBraille/bread-sdk), which
gives apps the display, keys and the reader's own lists and forms;
[breadpkg](https://git.librebraille.org/LibreBraille/breadpkg); and the
[Openbread](https://openbread.librebraille.org/) feed. Questions about them belong
on their [Discord](https://discord.gg/GFyGvpxPa). Braille Calendar is an
independent app, not made or supported by LibreBraille, HumanWare, APH or NLS.

## How it was made

The code was written with Claude, Anthropic's AI assistant, from the
maintainer's design and requests, and tested by the maintainer on a BrailleOne. The calendar logic has automated tests (`tests/`),
and every build is checked with the Bread SDK's ABI checker.

## License

MIT, in [LICENSE](LICENSE).
