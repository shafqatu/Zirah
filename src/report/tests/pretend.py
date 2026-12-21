#!/usr/bin/python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Half a year of made-up weeks for the weekly report's pictures and tries.

    pretend.py ZIRAH-WEEKLY HOME [UNTIL]

Writes the records of a made-up computer day by day (traffic, camera log,
updates, backups) and runs the real counter after each, as the timer does. HOME
gets the weeks: ZIRAH_WEEKLY_HOME=HOME ZIRAH_WEEKLY_NOW=2026-12-28T08:40:00
shows them. UNTIL is the last day it ran, 2026-12-28 by default (the Monday
after week 52, when Tiny Tasks began to go to new places); 2027-01-04 ends with
a quiet week. The places are made up; the addresses are public ones that only
stand for a country. Nothing is sent anywhere.

With PRETEND_STOPPED=1 Tiny Tasks also stops by itself three times in week 52, as
its locker diary tells."""
import datetime as dt
import json
import os
import random
import subprocess
import sys
import tempfile

GERMANY, IRELAND, NORWAY, SINGAPORE, AMERICA, FRANCE, HOLLAND = (
    "88.198.10.4", "52.208.10.4", "157.249.81.141", "128.199.80.12", "140.82.112.4", "51.158.10.4", "145.97.39.155")
MB, GB = 10 ** 6, 10 ** 9


def site(host, ip, size, count=1, denied=0, why="", up=0.0):
    return {"host": host, "ip": ip, "port": 443, "proto": "tcp", "bytes": size, "up": up, "count": count, "denied": denied, "why": why}


def app(key, name, icon, kind, sites):
    return {"key": key, "name": name, "icon": icon, "kind": kind, "system": key == "system", "bytes": sum(s["bytes"] for s in sites), "sites": sites}


def main():
    if len(sys.argv) not in (3, 4):
        sys.exit(__doc__)
    weekly, home = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    last = dt.date.fromisoformat(sys.argv[3]) if len(sys.argv) == 4 else dt.date(2026, 12, 28)
    first = dt.date(2026, 6, 25)
    rng = random.Random(52)
    if not any(os.path.exists(d + "/geoip") for d in (os.environ.get("ZIRAH_NETMON_GEOIP", ""), "/usr/share/zirah/geoip", "/usr/share/tor") if d):
        print("pretend.py: the country lists aren't on this computer (/usr/share/zirah/geoip): these weeks have no countries", file=sys.stderr)
    trackers = ["t%d.%s.example" % (i, n) for i, n in enumerate(
        "adsquare pixelate clickpath admeter beaconry trackly audiencer spotrank tagwell heatlog bannerly cohortly".split() * 5 + ["lastads"])]
    with tempfile.TemporaryDirectory() as src:
        def put(name, value):
            with open(os.path.join(src, name), "w", encoding="utf-8") as f:
                json.dump(value, f)
        env = dict(os.environ, ZIRAH_WEEKLY_SOURCES=src, ZIRAH_WEEKLY_HOME=home, TZ="Europe/Berlin")
        uses, history, times, missed, boots = [], [], [], {}, 0
        stopped = {"2026-12-22": 1, "2026-12-26": 2} if os.environ.get("PRETEND_STOPPED") else {}
        used = 190 * GB
        day = first
        while day <= last:
            iso, week, wd = day.isoformat(), day.isocalendar()[1], day.weekday()
            busy = {31: 2.3, 41: 1.6, 45: 1.3}.get(week, 1.0) * rng.uniform(0.8, 1.2)
            quiet = week == 53
            # (the browser's total is what the report shows; in week 52 most of it on one day)
            share = busy * 2.03 * GB if week != 52 else 14.2 * GB * [0.07, 0.05, 0.06, 0.64, 0.07, 0.06, 0.05][wd]
            sites = [site("day%d.example" % (day.timetuple().tm_yday * 3 + i), FRANCE if i else AMERICA, share * (0.6 if i else 0.4), 40) for i in range(2)]
            per = int((3912 if week == 52 else 3870 if quiet else 3800 * rng.uniform(0.9, 1.1)) / 7)
            n = 61 if week != 53 else 55
            sites += [site(trackers[i], AMERICA, 0, c, c, "list:trackers") for i in range(n) if (c := per // n + (1 if i < per % n else 0))]
            net = [
                app("app:firefox-esr", "Firefox", "firefox-esr", "app", sites),
                app("zirah:clouds", "Files", "org.zirah.Files", "app", [site("cloud.home.example", GERMANY, 2300 * MB / 7 * rng.uniform(0.9, 1.1), 12)]),
                app("app:org.zirah.Mail", "Mail", "org.zirah.Mail", "app", [site("imap.post.example", IRELAND, 310 * MB / 7, 30)]),
                app("zirah:weather", "Weather", "org.zirah.Weather", "app", [site("api.met.no", NORWAY, 0.57 * MB, 8)]),
            ]
            if wd == 1:
                net.append(app("system", "Zirah", "", "system", [site("github.com", AMERICA, 40 * MB), site("objects.githubusercontent.com", AMERICA, 1260 * MB)]))
            tiny = [site("tinytasks.example", HOLLAND, 0.4 * MB, 10), site("sync.tinytasks.example", HOLLAND, 0.04 * MB, 6)]
            new = day >= dt.date(2026, 12, 22)
            if new and not quiet:
                tiny.append(site("files.quickshare.example", SINGAPORE, 3.1 * MB, 4, 0, "", 3.0 * MB))
                if wd in (2, 5):
                    tiny.append(site("news.tinytasks.example", HOLLAND, 0.02 * MB, 1))
                companies = {1: 6, 2: 9, 3: 7, 4: 8, 5: 9, 6: 9}.get(wd, 8)
                tiny += [site("x%d.%s.example" % (i, n), AMERICA, 0, 4 + i % 2, 4 + i % 2, "list:trackers")
                         for i, n in enumerate("appmeter installrank pushpool deviceid usertrail adkit funnelly reengage lookalike".split()[:companies])]
            if day >= dt.date(2026, 10, 1):
                net.append(app("windows:tinytasks", "Tiny Tasks", "", "app", tiny))
            put("net-%s.json" % iso, {"date": iso, "known": True, "apps": net})
            put("net-%s.json" % (day - dt.timedelta(days=30)).isoformat(), {})

            if week == 52 and wd == 4:
                uses += [{"what": w, "app": "Firefox", "from": iso + "T15:02:00", "to": iso + "T15:50:00"} for w in ("camera", "mic")]
            if week == 52 and wd == 2:
                uses.append({"what": "mic", "app": "Recorder", "from": iso + "T10:00:00", "to": iso + "T10:12:00"})
            if week == 47 and wd == 1:
                uses.append({"what": "mic", "app": "Recorder", "from": iso + "T11:00:00", "to": iso + "T12:10:00"})
            if week not in (47, 53) and wd == 4 and week % 3 == 0:
                uses += [{"what": w, "app": "Firefox", "from": iso + "T16:00:00", "to": iso + "T16:30:00"} for w in ("camera", "mic")]
            uses = [u for u in uses if u["from"][:10] >= (day - dt.timedelta(days=8)).isoformat()]
            put("privacy-log.json", uses)

            at = int(dt.datetime.combine(day, dt.time(18, 30)).timestamp())
            if wd == 1 and not quiet:
                history.append({"time": at, "event": "updated", "version": "0.9.%d" % (week - 25)})
            put("updates.json", history[-100:])
            away = day in (dt.date(2026, 12, 24),) or dt.date(2026, 11, 13) <= day <= dt.date(2026, 11, 20)
            if away:
                missed[iso] = "away"
            else:
                times.append(at)
            put("backup-status.json", {"settings": {"ready": True, "enabled": True}, "times": times[-60:], "missed": missed})

            put("diary.json", {"settings": {"days": 30}, "apps": [{"key": "windows:tinytasks", "name": "Tiny Tasks", "icon": "", "days": [
                {"day": d, "crashes": n} for d, n in stopped.items() if d <= iso]}]})
            used += (12 if week in (52, 31) else 0.4 if quiet else 1.5) * GB / 7
            boots += 0 if wd in (3, 6) else 1
            put("now.json", {
                "now": iso + ("T23:10:00" if day < last else "T08:20:00"), "clockChecked": True, "used": int(used), "total": 512 * GB, "health": "ok",
                "versions": 212 if day >= dt.date(2026, 12, 20) else 180 + week, "boot": "boot-%d" % boots,
                "appsUpdated": {d: n for d, n in ((iso, 4 if wd == 1 and not quiet else 0),)},
                "crashes": {}, "changed": {"windows:tinytasks": "2026-12-22"} if new else {}})
            subprocess.run([weekly], env=env, check=True, stdout=subprocess.DEVNULL)
            day += dt.timedelta(days=1)


main()
