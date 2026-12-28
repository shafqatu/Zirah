#!/usr/bin/env python3
# The list of printers the Printer drivers add-on's drivers know (finish.sh):
# from CUPS's own answer (lpinfo -l -m, read from argv[1]), one line per
# printer, the best driver for it, written to argv[2] as
#   key <TAB> ppd-name <TAB> driver
# key: the printer's maker and model as Printers & Scanners makes it from the
# IEEE 1284 ID a printer gives (MFG/MDL) or announces on the network
# (usb_MFG/usb_MDL, ty), see keyOf() in src/controlpanel/printing.cpp, which
# must do the same. Sorted, so the same drivers give the same file.
import re
import sys

# Drivers that come with every Zirah (CUPS's own and cups-filters'): not the
# add-on's, so not in its list
BASE = ("drv:///sample.drv/", "drv:///cupsfilters.drv/", "everywhere", "driverless")
# foo2zjs's printers that need HP's firmware file at each start (hannah-foo2zjs,
# Debian's contrib part, isn't in the add-on), and HP's printers that need
# HP's closed plugin: no free driver here makes them print
NEEDS_FIRMWARE = re.compile(r"\b(laserjet|lj)\s*(1000|1005|1018|1020|1022|p100[5-8]|p1505)\b", re.I)
NEEDS_PLUGIN = re.compile(r"requires proprietary plugin|proprietary plugin", re.I)
# Which driver is best for a printer more than one knows: the printer's own
# kind first (brlaser for Brother's lasers…), PostScript from its maker's PPD,
# the big collections last
ORDER = ["brlaser", "SpliX", "foo2zjs", "hpcups", "ESC/P-R", "P-touch", "Dymo", "PostScript", "Gutenprint", "Foomatic"]


def norm(s):
    s = s.lower().replace("hewlett-packard", "hp").replace("hewlett packard", "hp")
    return re.sub(r"[^a-z0-9]", "", s)


def key_of(mfg, mdl):
    m, d = norm(mfg), norm(mdl)
    # (a maker is a name: "2506ci (KPDL)" has none)
    if not m or not d or not m[0].isalpha():
        return ""
    if d.startswith(m):
        d = d[len(m):]
    if d.endswith("series"):
        d = d[:-6]
    return m + "|" + d if d else ""


def device_fields(device_id):
    out = {}
    for part in device_id.split(";"):
        if ":" in part:
            k, v = part.split(":", 1)
            out[k.strip().upper()] = v.strip()
    return out


def driver_of(name, mm):
    n, m = name.lower(), mm.lower()
    if "brlaser" in n or "brlaser" in m:
        return "brlaser"
    if "splix" in n or "splix" in m:
        return "SpliX"
    if "gutenprint" in n or "gutenprint" in m:
        return "Gutenprint"
    # (hp-ppd's are HP's own PostScript descriptions, under ppd/hplip/)
    if n.startswith("postscript-hp:"):
        return "PostScript"
    if "hpcups" in m or n.startswith("hplip:") or "/hplip/" in n:
        return "hpcups"
    if "escpr" in n or "epson inkjet printer driver (esc/p-r)" in m or "esc/p-r" in m:
        return "ESC/P-R"
    if "ptouch" in n or "ptouch" in m:
        return "P-touch"
    if "dymo" in n:
        return "Dymo"
    f = re.search(r"foomatic/([a-z0-9_.+-]+)", m)
    if f:
        w = f.group(1)
        if w.startswith("foo2") or w in ("foo2zjs", "foo2xqx", "foo2hbpl2", "foo2lava", "foo2qpdl", "foo2slx", "foo2hiperc", "foo2oak", "foo2hp"):
            return "foo2zjs"
        if w == "postscript":
            return "PostScript"
        return "Foomatic"
    if re.search(r"\bps\b|postscript|\(recommended\)", m) or n.startswith("openprinting-ppds:") or n.startswith("lsb/"):
        return "PostScript"
    return "Foomatic"


def score(e):
    s = (len(ORDER) - ORDER.index(e["driver"])) * 10 if e["driver"] in ORDER else 0
    if "recommended" in e["mm"].lower():
        s += 5
    return s


def main():
    entries = []
    cur = None
    for line in open(sys.argv[1], encoding="utf-8", errors="replace"):
        line = line.rstrip("\n")
        if line.startswith("Model:"):
            if cur:
                entries.append(cur)
            cur = {"name": line.split("=", 1)[1].strip() if "=" in line else "", "mm": "", "id": ""}
        elif cur is not None and "=" in line:
            k, v = line.split("=", 1)
            k, v = k.strip(), v.strip()
            if k == "make-and-model":
                cur["mm"] = v
            elif k == "device-id":
                cur["id"] = v
    if cur:
        entries.append(cur)
    best = {}
    left = {"base": 0, "firmware": 0, "nokey": 0}
    for e in entries:
        if not e["name"] or e["name"].startswith(BASE):
            left["base"] += 1
            continue
        if NEEDS_FIRMWARE.search(e["mm"]) or NEEDS_PLUGIN.search(e["mm"]):
            left["firmware"] += 1
            continue
        e["driver"] = driver_of(e["name"], e["mm"])
        f = device_fields(e["id"]) if e["id"] else {}
        mfg = f.get("MFG") or f.get("MANUFACTURER") or ""
        mdl = f.get("MDL") or f.get("MODEL") or ""
        keys = set()
        if mfg and mdl:
            keys.add(key_of(mfg, mdl))
        # The make and model it's listed under, less the driver's words:
        # "Brother HL-L2300D series, using brlaser v6" → brother|hll2300d
        # (everything after a comma is the driver's: "Samsung ML-2160, 2.0.0";
        # "Epson XP-200 Series, Epson Inkjet Printer Driver (ESC/P-R) for Linux",
        # "HP Color LaserJet 3800 Postscript (recommended)" → epson|xp200, hp|colorlaserjet3800)
        mm = re.split(r",|\s+-\s+CUPS\+Gutenprint|\s+\((recommended|en)\)|\s+Foomatic/"
                      r"|\s+Epson Inkjet Printer Driver|\s+\(?(Postscript|PS3?|PCL\s*\d*|PXL|KPDL)\b", e["mm"], flags=re.I)[0]
        words = mm.split(None, 1)
        if len(words) == 2:
            keys.add(key_of(words[0], words[1]))
        keys.discard("")
        if not keys:
            left["nokey"] += 1
            continue
        for k in keys:
            if k not in best or score(e) > score(best[k]) or (score(e) == score(best[k]) and e["name"] < best[k]["name"]):
                best[k] = e
    with open(sys.argv[2], "w", encoding="utf-8") as out:
        for k in sorted(best):
            e = best[k]
            out.write("\t".join([k, e["name"], e["driver"]]) + "\n")
    drivers = {}
    for e in best.values():
        drivers[e["driver"]] = drivers.get(e["driver"], 0) + 1
    print("  printers the free drivers know: %d (%s); left out: %d of CUPS's own, %d needing HP's firmware or plugin, %d without a model"
          % (len(best), ", ".join("%s %d" % (d, n) for d, n in sorted(drivers.items(), key=lambda x: -x[1])), left["base"], left["firmware"], left["nokey"]))


main()
