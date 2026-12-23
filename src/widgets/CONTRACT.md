# Widgets and plugins: what the parts agree on

Designed on the canvas (WidgetsPlugins, "Widgets and plugins, without the
shell's keys") and taken as drawn on 21 Dec 2026 (0.9.6 wish 4). People see
"widget", "plugin", "script" and "Widgets & plugins"; never "sandbox".

The one rule: **nothing added by a person or a download ever runs inside the
shell, the lock screen or the compositor.** The shell is a protected program
(setgid `zirah-shell`, src/capture/program.cpp) that services trust by its
group, so it only ever *draws* what a plugin tells it, from data.

## The programs

| Program | What it is |
| --- | --- |
| `/usr/libexec/zirah/zirah-widgets` | the widget host: Zirah's own widgets, the "Add widgets" sheet, the "Add …?" card, the bar scripts. Started by the shell as its child; no special group; AppArmor `zirah-widgets` |
| `/usr/libexec/zirah/zirah-widget-walled` | one widget that a person made or added from a file, or the live previews of Control Panel's editor. Started by the host (or by Control Panel for previews); seals itself (Landlock, seccomp) before it reads the widget; AppArmor `zirah-widget-walled` |

The walls, from the inside out:

    zirah-shell (setgid)  |no code crosses|  zirah-widgets  |data only|  zirah-widget-walled, bar scripts

## Where things are

| Path | What |
| --- | --- |
| `~/.config/zirah/widgets.json` | written by the host only: placements, what was added and agreed to, the scripts switch |
| `~/.local/share/zirah/widgets/own/NAME/widget.qml` | a widget the person made ("Yours"); NAME is `[a-z0-9-]{1,40}` |
| `~/.local/share/zirah/widgets/shared/NAME/…` | a widget added from a `.zwidget` file ("Shared"), unpacked by the host |
| `~/.local/share/zirah/bar-scripts/FILE` | a bar script (runs only while "Scripts on the bar" is on) |

A widget's id: `zirah/clock`, `zirah/weather`, `zirah/events`, `zirah/computer`,
`zirah/battery`, `zirah/notes`, `zirah/worldclocks`, `zirah/photo` (Zirah's
own), `own/NAME`, `shared/NAME`. A placement's id is the widget id plus `#N`.

    widgets.json
    {
      "version": 1,
      "placed": [ { "id": "zirah/clock#1", "widget": "zirah/clock", "screen": "DP-1", "x": 360, "y": 64 } ],
      "added": { "shared/cricket-scores": { "title": "Cricket scores", "reads": [], "online": ["scores.example.org"],
                                            "file": "cricket-scores.zwidget", "when": "2026-12-21" } },
      "scripts": false
    }

`x`, `y` are the widget's top-left in the screen's logical pixels, from its
top-left (never mirrored for right-to-left). An own widget needs no "added"
entry: its folder is the person's own code, and what it reads and where it
goes online is read from its `widget.qml` each time it starts (below).

## A widget's file

`widget.qml` is QML whose root is `Widget` (import `Zirah.Widgets`). What it
may read and where it may go online are written in the root, as plain lists
of strings, so they can be read without running it:

    import Zirah.Widgets

    Widget {
        title: qsTr("Pomodoro")
        size: Widget.Small
        reads: []        // battery, computer, weather, calendar
        online: []       // host names, e.g. "scores.example.org"
        …
    }

`reads` names: `battery` (level, charging), `computer` (processor and memory
use), `weather` (Zirah's weather for the person's place), `calendar` (the next
events). The host reads the lists with a plain text scan of the root object
(`reads:` / `online:` followed by `[ "…", … ]`); anything it can't read counts
as nothing.

## A `.zwidget` file

UTF-8 JSON, at most 4 MB:

    { "zwidget": 1, "title": "Cricket scores", "reads": [], "online": ["scores.example.org"],
      "files": { "widget.qml": "import Zirah.Widgets\n…", "ball.png": "base64:iVBORw0…" } }

File names: `[A-Za-z0-9._-]{1,64}`, no folders, `widget.qml` required, at most
32 files. Text files as they are; anything else `base64:`. Opening one never
runs it: the host shows the card ("Add “Cricket scores”?") with what it reads,
where it goes online, where it shows and that it runs walled off; only Add
unpacks it into `shared/NAME` and records what was agreed in "added". At run
time the host passes the *agreed* lists, never the file's later ones.

## The host's D-Bus door: `org.zirah.Widgets`

Session bus, path `/org/zirah/Widgets`, interface `org.zirah.Widgets`. Anyone
at the seat can call it (it is the person's own desktop; nothing here gives
rights):

| Call | What it does |
| --- | --- |
| `ShowSheet()` | opens "Add widgets" (also the desktop's "Add widgets…" and Super+Shift+W, through the shell) |
| `AddFile(s path)` | opens the sheet with the card for that `.zwidget` |
| `Place(s widget)` | puts one more of it on the desktop, at the first free spot |
| `Remove(s widget)` | takes it off the desktop and the bar; a shared one's folder is deleted, an own one's moved to the Trash |
| `List() → s` | JSON array: `{ "widget", "title", "kind": "zirah"\|"own"\|"shared", "reads": […], "online": […], "bar": bool, "placed": n }` |
| `SetScripts(b on)` | the "Scripts on the bar" switch |
| signal `Changed()` | the list or the switch changed |

`zirah-widgets --add FILE` (the `.zwidget` file type's opener) and
`zirah-widgets --sheet` call the running host and end.

## Shell ↔ host: JSON lines on the host's stdin and stdout

The shell starts the host (`QProcess`, every other descriptor closed) and
starts it again if it ends (2 s, 10 s, then 60 s; not after 5 ends within 5
minutes). The host's stdout carries only these lines; its log goes to stderr.

host → shell:

    {"t":"item","id":"own/pomodoro","from":"Pomodoro","symbol":"tomato","text":"18:42",
     "head":"Pomodoro","sub":"18 minutes 42 seconds of focus left",
     "rows":[{"name":"pause","label":"Pause","symbol":"pause"},{"line":true},
             {"name":"m25","label":"25 minutes","radio":true,"on":true}]}
    {"t":"tile","id":"own/pomodoro","from":"Pomodoro","symbol":"tomato","text":"Focus","sub":"18:42","on":true}
    {"t":"gone","id":"own/pomodoro","kind":"item"}          (kind: item | tile)

shell → host:

    {"t":"row","id":"own/pomodoro","row":"pause"}           a menu row was clicked
    {"t":"tile","id":"own/pomodoro"}                        the tile was clicked
    {"t":"sheet"}                                           "Add widgets…" (desktop menu, Super+Shift+W)

The shell keeps what it is told within these limits and drops the rest:
`id` `[a-z0-9/#._-]{1,60}`; `from` ≤ 30 characters; `text` ≤ 24, `sub` and
`head` ≤ 60, a row's `label` ≤ 40, `name` ≤ 40; at most 12 rows; no control
or direction-changing characters (each text is shown isolated); `symbol` one
of the kit's symbols, and never one of Zirah's own (shield, network, wifi,
camera, microphone, lock, key, password): those become `puzzle`. A line over
8 KB, or more than 20 lines a second from the host, are dropped. On the bar an
item's id is `plugin:` + its id; a new one starts in "Not on the bar".

Scripts' items have the id `script/FILE`.

## Host ↔ walled widget: JSON lines on the walled one's stdin and stdout

    zirah-widget-walled --widget DIR --id ID --screen NAME --x X --y Y [--reads a,b] [--online host,host]
    zirah-widget-walled --preview DIR --out DIR      (Control Panel's live pictures)

host → walled: `{"t":"feed","battery":{…},"computer":{…},"weather":{…},"calendar":[…]}` (only what
was agreed; a whole snapshot each time, at most every 2 s), `{"t":"row","row":"…"}`, `{"t":"tile"}`,
`{"t":"look","look":{"name":"Frosted","dark":false,"night":false,"level":"Full","accent":"","textScale":1.0,
"uiFont":"","monoFont":"","rtl":false,"lang":"en"}}` (once at the start and on every change: Zirah.Ui
Theme's own properties, `accent` being `Theme.accentOverride`).

walled → host: `{"t":"item",…}`, `{"t":"tile",…}`, `{"t":"gone","kind":…}` as above (the host
stamps `id` and `from` itself), `{"t":"moved","screen":"DP-1","x":…,"y":…}`, `{"t":"remove"}`.

## Bar scripts

An executable file in `bar-scripts/` whose name is `[a-z0-9][a-z0-9._-]{0,49}`
(the bar's ids are lowercase; others are left alone). Run every N seconds (`name.5s.sh` → 5;
otherwise 10; at least 2), walled (no network, no home folder but its own
folder, nothing of the session bus), at most 5 s and 4 KB of output a run.
What it prints:

    :tomato: 18:42          the item: an optional :symbol:, then up to 24 characters
    ---
    Pause                   menu rows; "---" between rows draws a line
    Skip to the break

A click on a row runs it once more with the row as its first argument (and in
`ZIRAH_ROW`), then as usual.

## The Widgets kit (`import Zirah.Widgets`)

One QML module, `src/widgets/kit` (static library `zirahwidgetkit`, link
`zirahwidgetkitplugin`), used by the host (Zirah's own widgets), by the walled
program (a person's widget) and by its previews. Everything a widget draws
comes from here, so all widgets look like Zirah in each of the six looks.

| Type | What |
| --- | --- |
| `Widget` | the root, an Item that draws the widget's card itself (background, border, corner, shadow in the look): `title`, `size` (`Widget.Small` 200×176, `Widget.Medium` 300×150, `Widget.Large` 300×206, `Widget.Photo` 300×200; `width`/`height` may be set instead, 120–480), `reads`, `online`, `padding` (14 top/bottom, 16 sides), `bare` (true: no padding, the content fills the card, e.g. a photo), `sidePadding` (16), `default property` the content (a Column inside the padding; in right-to-left a narrow child of it moves to the right, while rows `width: parent.width` and anchored children mirror by themselves), signal `clicked()` |
| `Look` (singleton) | `ink`, `muted`, `accent`, `line`, `card` (the card's colour), `track` (a ring's or bar's empty part), `square` (the classic looks and Mono), `mono`, `dark`, `glass`, `rtl`, `font`, `name` (theme name), and `pick(normal, mono)`; also `border`, `bevel`, `shadow…`, `menu…`, `monoFont`, `night`, `classic` for the kit's own types |
| `Label` | Text in the look: `big` (20, bold), `huge` (50, light), `large` (40, light), `small` (11.5), `muted`, `bold`; wraps when given a width |
| `Symbol` | one of the symbols (BarItems.symbols): `name`, `size` (16), `color` (Look.ink) |
| `Ring` | `value` 0–1, `color` (Look.accent), `thickness` (9), `size` (88); its children sit in the middle |
| `Meter` | a bar: `value` 0–1, `color` |
| `Spark` | a line with the area under it: `values` (numbers), `max` (0: the largest), `color` |
| `Countdown` | not drawn: `length` (s), `left` (s), `running`, `text` ("m:ss", digits in the person's script), `start()`, `pause()`, `toggle()`, `reset()`, signal `done()` |
| `Fetch` | not drawn: `url`, `every` (s, at least 60; 0: once), `text`, `json`, `status` ("", "loading", "ok", "refused", "failed"), `fetch()`; only `https://` to a host in the agreed `online` list, else "refused" |
| `BarItem` | a plugin's item on the top bar: `symbol`, `text`, `head`, `sub`, `rows` (list of `MenuRow`), signal `picked(string name)` |
| `MenuRow` | `name`, `label`, `symbol`, `radio`, `check`, `on`, `line` |
| `QuickTile` | a tile in Quick settings: `symbol`, `text`, `sub`, `on`, signal `clicked()` |
| `Battery` | `present`, `percent`, `charging` (needs `reads: ["battery"]`) |
| `Computer` | `cpu` (0–100), `cpuHistory` (the last 30, one each 2 s), `memoryUsed`, `memoryTotal` (bytes), `memoryText` ("5.1 / 16 GB") (needs `computer`) |
| `Weather` | `known` (there is weather), `place`, `now` (°), `sky` (words), `high`, `low`, `glyph` (Zirah.Ui WeatherGlyph's names), `hours` ([{ `hour`: "18", `temp`: 20, `glyph` }], the next five) (needs `weather`) |
| `Events` | `list` ([{ `title`, `when` (words: "Tomorrow, 10:30"), `color` }], the next five) (needs `calendar`) |

Not in the kit, never: files, programs, other windows, the clipboard, keys
typed elsewhere, the network except through `Fetch`, `Image` and `Loader`
(the same agreed hosts, https), D-Bus. A `Window` a widget makes is closed.
A widget imports only QtQuick, QtQuick.Shapes, QtQuick.Layouts,
QtQuick.Window, QtQml, QtQml.Models, Zirah.Ui and Zirah.Widgets: nothing else
can load once the walled program has sealed itself (QtQuick.Controls fails),
and a widget folder with a `qmldir` of its own isn't loaded.

### What feeds the kit (`WidgetFeed`, C++ singleton in the kit)

`Battery`, `Computer`, `Weather`, `Events` and `Look` read `WidgetFeed`:
`battery`, `computer`, `weather`, `calendar` (as the JSON below), `look`
({ `name`, `dark`, `level`, `accent`, `textScale`, `rtl`, `lang` }), and
`allowed` (the reads allowed) and `online` (the agreed hosts). The language
is the program's own (LANG/LANGUAGE, which the host passes on; a new
language means a new session), not the look line's `lang`. From inside, a
widget's `BarItem`/`QuickTile` report through `reportItem`/`reportTile`…,
and the host's picks come back through `pickRow`/`clickTile`. In the host, Zirah's code fills it (Feeds,
src/widgets/host/zirah); in the walled program, the host's `feed` and `look`
lines do, only with what was agreed.

    battery:  { "present": true, "percent": 76, "charging": false }
    computer: { "cpu": 14, "cpuHistory": [12, 18, …], "memoryUsed": 5476083302, "memoryTotal": 17179869184 }
    weather:  { "place": "Lahore", "now": 21, "sky": "Clear", "high": 24, "low": 11, "glyph": "sun",
                "hours": [ { "hour": "18", "temp": 20, "glyph": "night" }, … ] }
              (glyph: Zirah.Ui WeatherGlyph's names: sun, partly, cloud, rain, snow, sleet, fog,
               thunder, night, nightCloud)
    calendar: [ { "title": "Dentist", "when": "Tomorrow, 10:30", "color": "#2563EB" }, … ]

### Showing a widget: `WidgetWindow` (kit)

A Window on the compositor's Bottom layer (under every window and card, over
the wallpaper and the desktop's icons), anchored top-left at the
placement's x, y on its screen (exclusive zone -1, so the margins count from
the screen's own top-left, as the "Add widgets" sheet's drop points do), as big as the widget plus room for its
shadow; only the card takes clicks. Dragging the card moves it (the margins
change, as Screenshot's pins move); letting go reports `moved(screen, x, y)`.
A right click opens a small menu inside the card: "Remove" (signal
`removeAsked()`), and for Zirah's own widgets the extra rows it is given.
Keyboard: none. The host and the walled program both use it. `autoOpen`
(true) shows it at once; false waits for `open()`. `WidgetLayer.freeze()`
makes every later setup, zone and keyboard change do nothing (the walled
program calls it before a widget's own code runs).

### Control Panel's previews

    zirah-widget-walled --preview DIR --out OUTDIR

draws the widget in DIR seven times, 2× pixels, as `frosted.png`,
`glass.png`, `gel.png`, `unix.png`, `gray.png`, `mono.png` and `urdu.png`
(Frosted, right to left), writes them (a new name, then renamed) and prints
`{"t":"drawn","n":N}`; then again 2 s later, and at once when a file in DIR
changes; `{"t":"error","line":L,"message":"…"}` when the QML doesn't load. It
ends when its stdin does. Walled like any person's widget (offline).

    zirah-widget-walled --script FILE [--row ROW]

walls itself (no network, reads only /usr, /etc and the script's folder,
nothing of the session bus) and then runs FILE (bar scripts, above).

## Keys for widgets (0.9.7)

Designed on the canvas (WidgetKeys, "Keys for widgets") and taken as drawn
on 23 Dec 2026, with the four picks as recommended. A widget may use an API
key the person pastes, without ever seeing it.

### Asking for one

The root of `widget.qml` (or a `.zwidget`'s `"keys"`) names, for each site
that needs a key, the site and how the key is sent, and may name where to
get one:

    Widget {
        online: ["api.railtime.example"]
        keys: ["api.railtime.example Bearer https://railtime.example/keys"]
    }

    HOST HOW [LINK]
    HOST   one of `online`, as `isHost()` takes it; never an `xn--` label
    HOW    Bearer        Authorization: Bearer KEY
           ?name         the address gets name=KEY (name: [A-Za-z0-9_.-]{1,40})
           Header-Name   that header is KEY ([A-Za-z0-9-]{1,40}; never Host, Cookie,
                         Content-Length, Transfer-Encoding, Connection, Proxy-…, Sec-…)
    LINK   https:// on HOST itself or a domain HOST is under ("Get a key at …");
           any other is left out

At most 4 keys, one per site. A `.zwidget`'s card shows the file's keys and
its `widget.qml`'s together; what the person agreed to is kept in
`widgets.json`'s "added" (`"keys": ["HOST HOW LINK"]`), as reads and online
are. An own widget's are read from its file each time it starts.

### Where a key is kept

In Zirah's keyring, through its control socket (src/keyring/control.h, ops
'P', 'G', 'D'; never the session bus), in the login collection, one item per
widget and site:

    attributes  { "xdg:schema": "zirah-widget-key", "widget": "shared/train-times", "host": "api.railtime.example" }
    label       Widget key: Train times (api.railtime.example)

The schema is outside `org.zirah.*` on purpose: only the program that saved
them, the widget host, reads them without the keyring asking (broker.h). Never
in a widget's folder, `widgets.json`, a `.zwidget`, a log or a problem report,
and Passwords neither lists nor exports them (they aren't in the passwords
collection). Removing a widget removes its keys. `widgets.json` keeps only
what can be shown about them:

    "keys": { "shared/train-times": { "api.railtime.example": {
        "set": "2026-12-23", "ending": "7f3a", "last": "2026-12-23T17:17:02", "refused": false,
        "days": { "2026-12-17": 30, …, "2026-12-23": 212 } } } }

`ending` is the key's last four characters, kept only for a key of 16 or more;
`days` the requests sent with it, the last seven days.

### The courier: `/usr/libexec/zirah/zirah-widget-net`

A widget with a key gets one, started by the host beside its walled program;
the walled program then has no network of its own at all (sealed offline),
and every request it makes (Fetch, Image, Loader) goes to its courier over a
socket the two share (descriptor 3 in both). The host hands the courier the
widget's keys on its stdin; the courier has no windows, no files of the
person's and, walled as an online widget is (Landlock: TCP port 443 only;
seccomp: no programs, no Unix sockets), reaches the agreed hosts only.

    zirah-widget-net --online host,host [--keys host,host] [--rate N]
    zirah-widget-net --check-wall

(The host starts `/usr/libexec/zirah/zirah-widget-net` and no other: the
`ZIRAH_WIDGET_NET` and `ZIRAH_WIDGET_WALLED` stand-ins work only in a build
configured with `-DZIRAH_WIDGETS_DEV_PROGRAMS=ON`, never in an image.)

(`--keys`: the sites that have a key; a request to one waits for the host's
"keys" line. `--rate`: requests a minute with a key, 30 unless said.)

What it does with a request:

- only `https://` to an agreed host, exactly (lower case, no user@, port 443
  or none, no trailing dot); GET, HEAD or POST; a body of at most 64 KB
- the widget's headers: at most 16, names as HTTP allows, values without
  line breaks, at most 1 KB; never Authorization, Proxy-Authorization,
  Cookie, Cookie2, Host, Connection, Content-Length, Transfer-Encoding, TE,
  Trailer, Upgrade, Keep-Alive, Expect, Via, Forwarded, X-Forwarded-…,
  Proxy-…, Sec-…, User-Agent, Accept-Encoding, Origin, Referer, Range,
  If-Range, Accept-Charset (a reply in pieces or in another encoding could
  carry a key past the masking), X-HTTP-Method-Override, X-HTTP-Method,
  X-Method-Override, nor the key's own header (they are dropped; User-Agent
  is Zirah's own, `Zirah-Widgets/1`). A widget without a key keeps its own
  network, with the same rules for methods and headers
- to a key's site: the key added as its HOW says (a `?name` already in the
  address is replaced). No key yet: nothing is sent, the answer is
  `needskey`, and the host is told
- certificates checked as always (a certificate error is never ignored), no
  proxy, nothing cached; 30 s without a byte, or 60 s from its start with
  its redirects, and it ends (`timeout`)
- redirects followed here, at most 5, only to agreed hosts over https, each
  a request of its own (the rate below): a request that carried a key never
  leaves its key's site (a redirect elsewhere is `refused`: whatever the site
  put in the address stays there), and a redirect whose address holds
  another site's key is refused
- the reply: the body (at most 8 MB, Fetch keeps 1 MB) and only these
  headers: Content-Type, Content-Language, Cache-Control, Expires, ETag,
  Last-Modified, Date, Retry-After, X-RateLimit-Limit/-Remaining/-Reset
  (a reply in part, 206, to a request with a key is `refused`). Masked
  whole before anything is cut short: the key, as sent, percent-encoded,
  JSON-escaped (`\/`, `\u00XX`), as HTML writes it and inside base64 (plain
  and for addresses, at any alignment) becomes `•••`, and so does any run of
  8 bytes of one of those in a row, in any case. A key changed or removed
  while the courier runs stays masked in every later reply (a site may send
  back a key it was given before). Errors are
  words of its own (`refused`, `needskey`, `toomany`, `certificate`,
  `timeout`, `toolarge`, `failed`), never Qt's message (which names the
  address); it writes nothing to the journal (no Qt or TLS warning either)
- at most 30 requests a minute with a key and 120 in all (`toomany`), each
  courier (a widget placed twice has two)

What masking can't do: a site that sends a key back changed some other way
(encrypted, hashed, in pieces of fewer than 8 bytes it chooses itself)
gives it to the widget. And a widget can do with its key whatever the key
allows on its own site, by any method the site accepts (some take a POST as
a DELETE): the card names the site, and a key with fewer rights is the
person's to make where the site offers one.

The shared rule ("a key only for its own site"), for anything else that sends
a person's key for them (Workflows' request box), is `src/widgets/net/rules.h`.

#### Widget ↔ courier (descriptor 3)

Frames: 4-byte big-endian length, then a JSON object; a request or a reply
whose `size` is not 0 is followed by a second frame of that many bytes (its
body).

    widget → courier  {"id":7,"method":"GET","url":"https://…","headers":{"Accept":"application/json"},"size":0}
                      {"id":7,"t":"cancel"}
    courier → widget  {"id":7,"status":200,"reason":"OK","headers":{"Content-Type":"application/json"},"size":5123}
                      {"id":7,"status":0,"error":"needskey","size":0}

#### Host ↔ courier (its stdin and stdout, JSON lines)

    host → courier  {"t":"keys","keys":[{"host":"api.railtime.example","how":"bearer","name":"","key":"…"}]}
                    (how: bearer | query | header; key "" while there is none)
    courier → host  {"t":"used","host":"api.railtime.example","status":200}   a request went with the key
                    {"t":"needs","host":"api.railtime.example","why":"missing"|"refused"}   (refused: the site said 401)

#### Host ↔ walled widget, added

    host → walled   {"t":"key","state":"ok"|"missing"|"refused","host":"api.railtime.example"}
    walled → host   {"t":"askkey"}       the kit's "Add key…" was clicked

    zirah-widget-walled --widget … --courier       (descriptor 3 is its courier; sealed offline)
    zirah-widget-walled --preview DIR --out DIR --courier

### Asking for the key

Only the host asks, in its own windows, outside the widget's walls (the
widget can't draw, change or read them; widgets never get the keyboard):
the "Add …?" card (a paste field per key, "Add without a key", "Add widget"
once each field has one), and the key card ("Key for “Air quality”") when a
widget's kit face "Needs your key" asks, or Control Panel's Change… does. The
card may offer the key another widget has for the same site, sent the same
way (the person chooses; then it's copied into this widget's own item); only
when Control Panel asked, never when the widget did (a widget can make its own
site refuse its key). A key is never shown again: only its ending.

Each keyring item carries, besides the widget's name and the site, the
widget's key id (`"id"`, 32 hex digits, widgets.json's `"keyIds"`): a new one
each time a widget is added, and gone when it is removed (or its own
folder deleted), so a widget added
or made again under an old name never finds the old one's keys. A removed
widget's items leave the keyring with it; if the keyring doesn't let them go
(locked, not running), widgets.json keeps them under `"forget"` (`{ "widget",
"id" }`) and the host tries again at its next start.

### org.zirah.Widgets, added

Control Panel's only: each answers a caller that runs
`/usr/bin/zirah-control-panel` with nothing loaded into it or steering it
(src/capture/trust.hpp, `runs` and `distrust`), and refuses anything else on
the session bus (AccessDenied).

| Call | What it does |
| --- | --- |
| `Keys(s widget) → s` | JSON array: `{ "host", "how", "name", "link", "set": bool, "since", "ending", "state": "ok"\|"missing"\|"refused", "days": [7 numbers, oldest first], "week", "last" }` |
| `AskKey(s widget, s host)` | the host's key card for it (Change…) |
| `RemoveKey(s widget, s host)` | out of the keyring; the widget then needs one again |
| `PreviewCourier(s widget) → h` | own widgets only: a courier with that widget's keys, for Control Panel's live pictures; the descriptor is the preview's end |

### The kit, added

`Fetch` gains `method` ("GET", "HEAD", "POST"), `body` (a string) and
`headers` (an object; never Authorization or Cookie: Zirah's), and `code`
(the HTTP status, 0 if none). `WidgetFeed.keyState` ("" | "missing" |
"refused") and `keyHost` say whether the widget's key is missing or was
refused; `Widget` then shows the "Needs your key" face over its content, and
its "Add key…" calls `WidgetFeed.askKey()`.

## Who builds what (0.9.6)

| Folder | What |
| --- | --- |
| `src/widgets/kit/` | the kit, `WidgetFeed`, `WidgetWindow`, its Layer copy (`WidgetLayer`) |
| `src/widgets/walled/` | `zirah-widget-walled` (seal, runtime, previews, scripts) and its AppArmor profile |
| `src/widgets/net/` | `zirah-widget-net`, the courier (0.9.7), and `rules.h`, the rules for a key and a request |
| `src/widgets/host/` | `zirah-widgets`: widgets.json, the D-Bus door, the shell's lines, the walled ones, scripts, `.zwidget`, the sheet and the card; its AppArmor profile |
| `src/widgets/host/zirah/` | Zirah's eight widgets (Clock, Weather, Next events, This computer, Battery, Notes, World clocks, Photo frame) and `Feeds` that fills `WidgetFeed` from Zirah's own sources; `files.cmake` |
| `src/controlpanel/` | Widgets & plugins: the list, the scripts switch, Make a widget (editor, live previews), Add from a file…, Share as a file… |
| `src/shell/` | `Plugins` (plugins.h), the plugin menu, Quick settings tiles, "Add widgets…" in the desktop's menu, Super+Shift+W |
