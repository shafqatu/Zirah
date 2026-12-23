# The professor's weekly report: what the parts agree on

Designed on the canvas (WeeklyReport, WeeklyReportAround) and taken as drawn (18
Dec 2026). Once a week the professor says in four lines what this computer did:
where the apps went, what was stopped, when the camera and the microphone were on,
updates, backups and the disk. **Fixed rules and ready sentences, no AI.** It's
counted on this computer, as the person, for that person only, and nothing leaves.

Never in it: which sites were opened in a browser (only how much), what was
written, typed or said, how long anyone worked or used an app, and what others on
this computer did.

Words: "the weekly report", "new places", "worth a look", "It's fine". Never
"suspicious", "safe", "spying" or a score.

## The programs

| Program | Runs as | What it does |
| --- | --- | --- |
| `/usr/libexec/zirah/zirah-weekly` | you | counts the days that are over and the weeks they make, then ends |
| `/usr/bin/zirah-report` | you | the windows (app id `org.zirah.WeeklyReport`, not in the app list) |

    zirah-weekly                     count what isn't counted yet
    zirah-weekly forget              take the names of sites out of every week now

    zirah-report                     the newest week
    zirah-report 2026-W52            that week
    zirah-report 2026-W52 --look ID  one thing in it ("places|windows:tinytasks")
    zirah-report --weeks             the earlier weeks
    zirah-report --how               how the report is made

`zirah-weekly.timer` (a user unit, on by default) runs the counter two minutes
after sign-in and every six hours, just past midnight among them; the shell runs
`zirah-weekly.service` itself a little after sign-in, before it looks whether a
card is due. The window is `org.zirah.WeeklyReport` on your own bus:
`Show(ARGS, TOKEN)`. The shell has `AskAboutWeek(KEY)` (the professor's card,
about that week) and `ProfessorAnswers()` (his AI is on).

Settings: Control Panel › Notifications › The professor's weekly report
(`zirah-control-panel --page notifications/weekly`).

## What's kept

`~/.local/share/zirah/weekly/`, folder 0700, files 0600:

| File | What | How long |
| --- | --- | --- |
| `days/2026-12-22.json` | a day's sums | 70 days |
| `weeks/2026-W52.json` | a week's | 53 weeks |
| `counter.json` | counted since when, the starts of the last days, the first day each app used the camera or the microphone | |
| `seen.json` | weeks read, cards shown, what's fine, weeks the person deleted | |

`~/.config/zirah/weekly.json`: `{"when": "every" | "new" | "never", "off": [parts]}`.
Parts: `went`, `stopped`, `used`, `updates`, `files`, `computer`. A part that's off
isn't asked for at all. With "never" nothing is counted; what's there still gets
older and goes.

**Names of sites go after 30 days** (kNameDays), as in the firewall's own record;
how many there were stays. A browser's sites, a mail program's and those of apps
that go where you tell them (Files, Downloads, boxes, commands) are never written
down, only how much. Of a place without a name (a bare IP address) only the country
is kept.

## How it counts

- **A day is yours, not the world's:** midnight where the computer is. A day with
  a clock change has 23 or 25 hours and counts as one day.
- **A week** goes from Monday to Sunday and has the calendar's number (ISO 8601):
  week 53 of 2026 ends on 3 January 2027.
- **Days are summed when they end.** The first run after midnight closes the day.
  A computer that's off on Monday loses nothing: the firewall keeps 30 days, so
  days are still counted later. The camera's record is only 8 days long, so days
  older than that say nothing about it rather than "not once".
- **The first report** comes after the first whole week, Monday to Sunday.
- **New places** are compared with the 28 days before. An app that only just came
  goes to new places naturally: it's watched once it has been online on three days,
  the first a week ago. A place that carries the app's own name
  ("news.tinytasks.example") is called its maker's. The app is worth a look when a
  new place isn't its own and nobody knows it, or when three or more known ones
  that aren't its own are new. Only once: a week later the same places aren't new.
- **Other things worth a look:** the camera, the microphone or the screen used by
  an app for the first time; Zirah went back to an older version; no backup for
  days; the disk 90% full or not healthy; one program that stopped three times or
  more. Three at most on the page.
- **What stopped by itself** is counted from systemd's crash files, and for Windows
  apps, which leave none, from the locker diary (`Week` of org.zirah.Diary1:
  `days[].crashes`, `name` and `icon` of the `windows:` keys; asked once a round, 5
  seconds at most). Each program comes from one of the two only: the diary's crashes
  of Store and box apps were told it from those same files, and the files of
  `/usr/lib/zirah/windows` aren't counted. An app left out of the diary isn't
  counted, nor is any with all four of the diary's kinds off; what was counted of it
  in a week that isn't over goes, a finished week stays as it is.
- **"It's fine"** is for that app and that kind of thing, for good. For a late
  backup or a full disk it's for that week. Control Panel lists them, with the way
  back.
- **The clock isn't right yet** (a flat battery: another year until the internet
  has been asked): nothing is counted and nothing is thrown away.

## Whose traffic

The security service answers `Day("2026-12-22")` (org.zirah.Security1) with that
day's traffic of **whoever asks** and of the system itself. Who asks is the uid the
bus gives, never a word from the caller. Another person's apps aren't in the
answer, and a service account gets only the system's. tst_report.cpp (onlyYourOwn)
checks it with two people.

`SetSiteRule(key, host, "deny")` blocks one place for one app and
`SetSiteRule(key, host, "forget")` takes back a block of your own (Undo); both only
for your own apps. The window says "blocked" once the firewall lists the rule.

## The professor, asked

`Weekly.forProfessor(KEY)` is all the AI gets about a week: five facts in plain
words and what it may do (open Network Monitor; block one of the places that
aren't known, with Undo). The conversation isn't kept, isn't in his window, and
nothing else of the computer's is looked up for it. With the AI off the report is
the same, and the button opens Network Monitor.

## What others build in

`sources.cmake` has the lists: the shell (Monday's card, the dot on his face, his
card about a week) and Control Panel (the page) build in `core/`, `client/` and a
few QML files. `Weekly` (client/weeklyclient.h) is the QML side of all of it.

Lending this computer (src/lend): `Weekly` asks zirah-lendd's `History()` (for the
computer's own people, not a borrower; again at its `Changed`), and puts the
lendings that ended in a week into it as `lent` when it's shown, never into the
files: Monday's card says "Lent once: to Alex, for 53 minutes. Nothing of yours
was reached." and the report has a card with that, what the walls stopped and
what was plugged in. It isn't among the AI's facts. With `ZIRAH_LEND_SAMPLE=DIR/lend.json`
the lendings are `DIR/lend-history.json`.

The locker diary (src/diary): `See its diary` opens `security/diary/KEY` (for a
Windows app that stopped three times, the last day it did) and `Put
it back to Monday…` opens `security/diary/KEY/back/WAY`, with the newest way from
before the change, as `zirah-diary ways KEY` lists them. Neither shows without
the program.

`zirah-backup` writes the days a backup didn't come to (`missed`, "away",
"failed" or "travelling") into its status file, so "the drive wasn't plugged in" can
be said. Days away on a trip (src/travel) aren't counted as missed.

## Pictures and tries

    src/report/tests/pretend.py ZIRAH-WEEKLY HOME [UNTIL]

makes half a year of made-up weeks by running the real counter day by day
(`ZIRAH_WEEKLY_SOURCES` is a folder with a pretend computer's records). Then
`ZIRAH_WEEKLY_HOME=HOME ZIRAH_WEEKLY_NOW=2026-12-28T08:40:00` shows them in
`zirah-report` (with `ZIRAH_SNAPSHOT=out.png`), `zirah-control-panel` and
`zirah-shell` (`ZIRAH_SHELL_PICTURE_WEEKLY=card`, or a week's key). With
`ZIRAH_WEEKLY_HOME` set nothing is blocked, counted or sent anywhere.

Tests: `make tests APP=report`. Only one of them needs the country lists (the two
data files of `tor-geoipdb` that the image carries as `/usr/share/zirah/geoip`;
the tor program itself is never needed): without them it's skipped and says so,
and the made-up weeks have no countries.
