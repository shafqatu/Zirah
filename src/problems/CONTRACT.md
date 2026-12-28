# Problem reports: what the parts agree on

Designed on the canvas (ReportProblem, ReportsAround) and taken as drawn (21 Dec
2026, 0.9.6 wish 7). When an app stops by mistake, or something doesn't work, a
person can send a report so it can be fixed. **Reports go only to Zirah's own
receiver** (`reports.zirah.org`, run by Zirah's maker). Nothing goes to GitHub and
nothing is saved as a file to send another way. Offline, or while the receiver
isn't answering, a report waits on this computer.

**On from 0.9.10.** The image ships with `https://reports.zirah.org` in
`/usr/share/zirah/problems/receiver` (switched on 26 Dec 2026). While that file is
empty or missing (a build without a receiver, as up to 0.9.9), every part of this is
hidden: no strip on the "stopped" card, no Control Panel card, no Welcome choice, no
Help entry, and the timer doesn't run. Switching it on sends nothing by itself: the
choice stays "Ask me each time" until the person picks another, and every report
goes only after the person presses Send (user, 26 Dec 2026). That Send is always
the report window's, under the report itself: the "stopped" card has none of its
own, its "Look and send…" opens the window (user, 26 Dec 2026: "Show report first").

Words: "problem report", "by themselves", "Ask me each time", "Don't ask",
"Taken out on this computer", "Ask to delete". Never "telemetry", "diagnostics" or
"crash dump".

## The three ways (the person's choice)

| Choice | What happens |
| --- | --- |
| Ask me each time (the start) | The "stopped" card asks: Look and send… opens the report in its window, Don't send drops it. Nothing goes without the window's Send. |
| Send them by themselves | Only for Zirah and Zirah's own apps: a crash report goes without asking, with no words and no log. Store, box and Windows apps still ask. |
| Don't ask | Nothing is sent. Console still keeps what happened. |

"By themselves" counts only with the date of the yes and the version of the words
the person saw (`words`, now 1): `~/.config/zirah/problems.json`

    {"mode": "itself", "since": "2026-12-21T14:40:00+05:00", "words": 1}

Without `since` or `words`, it counts as "ask". Turning it off drops what was waiting
to go by itself. Welcome writes the file for the new account (`problems=` in
`zirah-welcome-helper finish`), Control Panel › Privacy changes it, and the card's
"Send these by themselves from now on" box sets it when the person presses Look and send…
(the crash in front of them still goes only with the window's Send).

## The programs

| Program | Runs as | What it does |
| --- | --- | --- |
| `/usr/bin/zirah-problems` | you | the window (app id `org.zirah.Problems`, not in the app list) |
| `/usr/libexec/zirah/zirah-problems-agent` | you | makes the reports that go by themselves, sends what waits, asks for news, tidies |
| `/usr/libexec/zirah-problems-send` | you, sealed | the only part that goes online: one request, then ends |

    zirah-problems                           report a problem (pick the app)
    zirah-problems --app ID [--pid N]        report a problem with that app
    zirah-problems --crash PID|desktop [--app ID] [--name NAME]
                                             look at the report about that crash
    zirah-problems --oom PID --at MS [--app ID] [--name NAME]
                                             about an app Linux stopped for using all
                                             the memory (Console's Crash reports)
    zirah-problems --log CURSOR              about one error or warning in the log
                                             (Console's Log: Report this…)
    zirah-problems --check PATH              Zirah Doctor's check of this computer
                                             ("Will Zirah work on this computer?")
    zirah-problems --see REPORT-ID           one report sent or waiting
    zirah-problems --waiting                 what waits to go
    zirah-problems --privacy                 who keeps reports, and why
    zirah-problems --how                     how a report travels

It's one window: a second start shows the first (D-Bus `org.zirah.Problems`,
`/org/zirah/Problems`, `org.zirah.Problems1.Show(args, activationToken)`), and
doesn't throw away a report being written.

`zirah-problems.timer` (user) starts the agent 5 minutes after sign-in and every 30
minutes; the shell starts it at once after a yes (`systemctl --user --no-block start
zirah-problems.service`). Both have `ConditionFileNotEmpty=` on the receiver file.
The service's hardening is light on purpose: what a unit forbids, its children
inherit, and the sealed sender needs its own namespaces, internet sockets and an
AppArmor change of profile.

## What's kept here (`~/.local/share/zirah/problems/`, 0700, files 0600)

| Path | What |
| --- | --- |
| `reports/<id>.json` | one report: `id`, `made`, `state` waiting/sent, `sentBy`, the body, and once sent its `number`, `key` and `status`; one that went by itself has the `ask` it was made for |
| `asks/<id>.json` | the desktop's asks, only for reports that go by themselves: `pid`, `appId`, `appName`, `sentBy` itself, `desktop` (the agent ignores any other); the agent drops one once its report is made, or none will be. The card follows its ask: "will be sent when it can be" while it or its report waits, "was sent" once the receiver has it, nothing when none was made |
| `state.json` | `sentEver`, today's reports by themselves (`count`, `signatures`), the day of the last status question |

The window, the agent, Control Panel and the shell's card all make these folders
through `makeFolders()`, 0700 from the start, and close one that's open to others
(before 0.9.10 the first to make it gave it 0775).

Waiting reports are deleted after 30 days, sent ones after 90 (the receiver deletes
its copy after 90 days too), but a check sent with the list tick stays: its key
removes its row on the public list, which outlives the report (below). Asks nobody
took are dropped after a day.

## What a report holds

The person sees the whole report before it goes (the paper in the window), and
can switch parts off or take out any word ("Take it out").

| Part | Crash | Problem | By itself |
| --- | --- | --- | --- |
| The app, its version, its id | yes | yes | yes |
| When it stopped, the signal | yes | – | yes |
| Where it failed (16 steps, names only) | on | – | yes |
| Their own words | if written | What happened / What they expected | **never** |
| What the app wrote (its journal: the lines before a crash, or 10 minutes, at most 40 lines) | on | on | **never** |
| Zirah's version, chip, memory, graphics, language | on | on | yes |
| When they said yes, to which words | – | – | yes |

Two more come only by hand, from Console, and never go by themselves whatever the
choice (user, 26 Dec 2026: "Yes, add both"); both fit what the receiver already takes:

| Report | Goes as | What it holds |
| --- | --- | --- |
| An out-of-memory stop (`--oom`) | `kind` crash, `signal` SIGKILL, no `frames` | the app, when, "stopped by Linux for using all the memory", how much it held of the computer's memory and the figures from the kernel's "Out of memory: Killed process" line (total-vm, anon-rss, file-rss, shmem-rss, pgtables, oom_score_adj), the app's last 10 lines, their words |
| A line of the log (`--log`) | `kind` problem, `problemKind` doesnt-work, `app.id` the program's name made safe (letters, digits, `._+-`) | the line, when, its level, the program and unit, up to 5 lines before and after it from the same program (same `_PID`, or the kernel's, in the same boot, within 10 minutes), their words |

### A check of a computer (`--check`)

Zirah Doctor's "Will Zirah work on this computer?", run from the install stick
before installing, writes `/var/lib/zirah/checks/<id>.json` (0644) and runs
`zirah-problems --check PATH`. The window reads PATH only if it is a regular file
inside `/var/lib/zirah/checks/` or the person's `~/.local/state/zirah/doctor/`
(links followed to where they really point, the file itself opened without
following one), of at most 128 KB; anything else shows "This check can't be
opened." The file:

    {"format": 1, "id": "c-3f9a0c21b7d4e8aa", "made": "2026-12-28T10:41:00+05:00",
     "zirah": "0.9.12", "arch": "x86-64", "fromStick": true, "took": 292,
     "computer": {"maker", "model", "cpu", "memory", "gpu": […], "wifi", "chassis"},
     "parts": [{"key", "verdict", "value", "detail", "step"}, …],
     "text": "Zirah check · format 1\n…"}

checked as the receiver checks it: format 1; `maker`, `model`, `cpu`, `wifi` one
line of up to 80 characters, `memory` and `chassis` up to 40, `gpu` at most three
of up to 80; 1 to 14 parts, each once, of `wifi bluetooth speakers mic camera
graphics touchpad keys sleep battery fingerprint disk secureboot printers`, each
`works`, `step` (works after a step), `notyet`, `nothere` (none in this computer)
or `untried`; `value` one line of up to 120, `detail` up to 400, `step` empty or
like `addon:nvidia` (`^[a-z0-9:+._-]{1,40}$`); `text` 1 to 60,000 characters.
Other fields are never read.

| Report | Goes as | What it holds |
| --- | --- | --- |
| A check (`--check`) | `kind` check, `app` `org.zirah.Doctor` "Zirah Doctor" with Zirah's version, `sentBy` person, no `signal`, `frames` or `problemKind` | the file's `text`, cleaned once more here (and anything taken out by hand), and the `check` object below |

It goes only with the window's Send, never by itself: "Send these by themselves"
never applies to a check (it is never asked through the desktop's card). The page
has a second tick, **off at the start**: "Also add this computer to the public
list on zirah.org", with the row it would add under it, exactly as it would
appear (the maker and model, the chips, the Zirah version, the month, a dot for
each part). Only with that tick is `check.list` true; the receiver's owner looks
at each row before it goes up, and it stays until it is removed with the
report's key (the page "Remove from the list", which is the report's delete).

The cursor is the journal's own `__CURSOR`, checked for its shape before
`journalctl --cursor=` is asked; a line the journal no longer has shows "This line
can't be found in the log any more."

Taken out on this computer, before anyone sees it, and marked ‹…›: the home
folder (‹home›), names of the person's files and folders (‹file›; standard folders
like Documents stay), drives (‹drive›), the account's and real names (‹you›), the
computer's names (‹computer›), Wi-Fi networks (‹wifi›), and internet, hardware and
mail addresses and links (‹address›). Words taken out by hand become ‹taken out›.
Names go where they are names (and /home/<account> is the home folder): system
paths and units' names stay readable, even for an account called "dev" or "run"
("/dev/dri", "/run/user/1000", "user@1000.service" is no mail address).

Limits: a report's text at most 60,000 characters, its body 64 KB. By themselves:
at most 5 a day, and the same crash (app, signal, first 3 steps) once a day.

## The receiver's API (format 1)

`/usr/share/zirah/problems/receiver` holds one line: the receiver's address,
`https://…` (plain `http://` only to 127.x, 10.x, 192.168.x or localhost, for
tests). `/usr/share/zirah/problems/privacy.json` fills the privacy page's two
blanks, who keeps the reports and how to write to them:

    {"keeper": "Shafqat Ullah", "contact": "oszirah@gmail.com"}

Where they're kept (Cloudflare, Inc., in the EU) and why an American company may
keep them (the EU-U.S. Data Privacy Framework) are in the page's sentences themselves, so
they're translated with them; a move to another host means new sentences in all
34 languages. Reports stay off while the receiver file is empty, however
`privacy.json` is filled.

The sealed sender reads one JSON request on stdin and answers one line:

    {"op":"send","body":{…}}                      → {"ok":true,"number":"R-7K3F2","key":"…"}
    {"op":"status","numbers":["R-7K3F2"]}         → {"ok":true,"statuses":{"R-7K3F2":{"state":"read","fixedIn":null}}}
    {"op":"delete","number":"R-7K3F2","key":"…"}  → {"ok":true}
    any of them, failing                          → {"ok":false,"error":"offline"|"busy"|"refused"|"failed"|"off"}

| Request | Answer |
| --- | --- |
| `POST /v1/reports` (JSON, ≤ 64 KB) | `201 {"number","key"}`; 400 bad field, 413 too big, 429 more than 20 an hour from one address, 503 full |
| `POST /v1/status` `{"numbers":[…]}` (≤ 50) | `200 {"statuses":{N:{"state":"sent"/"read"/"fixed","fixedIn"}}}`, `gone` for unknown; 429 more than 120 an hour |
| `DELETE /v1/reports/N` with `Authorization: Key <key>` | 204; a wrong key and an unknown number get the same 404. It removes a check's row on the public list too, even after the report is gone |
| `GET /v1/computers` (for zirah.org, not Zirah) | `200 {"format":1,"computers":[{made, maker, model, cpu, gpu, wifi, zirah, arch, parts}]}`: the rows the owner showed, newest first, at most 2000; `Cache-Control: public, max-age=300`; the only answer with CORS, `Access-Control-Allow-Origin: https://zirah.org` |

The body:

    {"format": 1, "kind": "crash"|"problem"|"check", "sentBy": "person"|"itself",
     "app": {"id", "name", "version"}, "zirah": "0.9.6", "arch": "arm64",
     "signal": "SIGSEGV", "frames": ["QImage::transformed()", …],    (crash)
     "problemKind": "doesnt-work"|"looks-wrong"|"too-slow"|"closed-or-froze"|"idea",   (problem)
     "check": {"computer": {"maker", "model", "cpu", "memory", "gpu": […], "wifi", "chassis"},
               "parts": {"wifi": "works", …}, "steps": ["addon:nvidia", …],
               "list": true|false},                                    (check; app.id org.zirah.Doctor)
     "consent": {"since", "words"},                                    (by itself)
     "text": "Zirah problem report · format 1\n…"}

A check's `computer` fields are cleaned here like the text (only those given go),
`parts` gives each part's verdict, `steps` (at most 14) the steps that make parts
work, and `list` is the second tick. The receiver keeps the row for the list apart
from the report, holding only the month, maker, model, cpu, gpu, wifi, Zirah's
version and architecture and the verdicts (`receiver/README.md`).

No cookies, no address kept: the receiver keeps no internet address (it counts
reports per address with an HMAC whose salt lives an hour in memory). The receiver
is `receiver/` (Node, no packages); see its README to run it.

## Switching it on

1. Run the receiver (`receiver/README.md`), at `https://reports.zirah.org`.
2. Check that `mkosi/mkosi.extra/usr/share/zirah/problems/privacy.json` still names
   the keeper, and have the privacy page's text checked (`receiver/README.md`,
   "What the privacy page says").
3. Put the address in `mkosi/mkosi.extra/usr/share/zirah/problems/receiver`.

Done on 26 Dec 2026 for 0.9.10, after the checks at the top of `website/privacy.html`
(one left for the user: an EU representative).

OpenSnitch lets only `zirah-problems-send` reach `reports.zirah.org` (rules 045 and
065); another host needs those rules changed too.
