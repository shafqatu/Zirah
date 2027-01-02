#!/usr/bin/env python3
"""Zirah's website (website/), put together into a folder to serve.

    python3 website/build.py [--out DIR] [--offline | --releases FILE]
                             [--repo OWNER/NAME] [--base-url URL] [--help-page]

The pages are website/*.html, site.css and site.js, with the top bar and
the footer from website/parts/ ({{nav}}, {{footer}}), the list of features
from website/features.txt ({{features}}) and the home page's screenshots from
website/screenshots.txt ({{screenshot_tabs}}, {{screenshot_panels}}). This adds
what they show, from where it already lives in the repository, so nothing is
kept twice:
  - the site's own pictures from website/pictures/: the screenshots
    (s-NAME.webp and their thumbnails t-NAME.webp) and the install guide's
    (i-NAME.webp), real ones of Zirah, made small already;
  - the professor from branding/professor/ (moving, and a still for
    people who ask for less motion; needs webpmux, Debian/Homebrew "webp");
  - app icons from branding/icons/frosted, and Zirah Doctor's, made here: his
    head on its teal tile (needs cwebp and dwebp);
  - the logo from branding/ (branding/mark.py: the round shield, and the
    crest with the helmet in front);
  - fonts from usb-maker/ui/fonts/ and website/fonts/ (cut down to the
    letters the site uses, as WOFF2, when Python has fontTools and brotli;
    otherwise as they are);
  - the release key fingerprints from keys/release/FINGERPRINTS;
  - the pictures of Control Panel's "More pictures" shelf, website/wallpapers/
    (/wallpapers/NAME.webp), each checked against the size and SHA-256 that
    Zirah's images have for it (branding/wallpapers/index.json "more"): a
    computer keeps only that exact file, so a changed one would be refused;
  - with --help-page only: help.html and help/, the page for a friend
    without Zirah ("Get help from a friend", src/friend/CONTRACT.md). No
    other page links to it; the published site has it (website.yml) since
    Zirah computers meet at Zirah's own meeting point, as the page does;
  - the newest published Zirah release, read from GitHub's API: its
    images and the signed checksums. Each image's description,
    zirah_VERSION_ARCH.json, is read from the release. From 0.9.12 it has
    "iso": {name, size, sha256, urls}. With "urls" empty, the .iso is in the
    release itself; otherwise the first address is the download (x86-64's
    .iso is over GitHub's 2 GiB limit, so that is SourceForge). Its
    "mirror" (scripts/release.conf's Mirror=, the folder
    downloads.sourceforge.net/project/NAME/vVERSION/), or else an address
    in such a folder, says the release has a mirror there, which carries
    every image file and the checksums ("or from SourceForge", "Mirror:
    SourceForge").
    Descriptions without "iso" (0.9.11 and older) give the .raw.zst or its
    parts, as before. And USB Maker's builds and Zirah for Mac's zip from their
    own newest releases (usb-maker-v…, mac-v…, from 0.9.9; Zirah Remote's
    remote-v…, from 0.9.12), or from the
    newest image release that still carries them (0.9.8 and older did).
    Drafts and pre-releases are never shown. --offline leaves it out (the
    page then says no release is out yet); --releases FILE reads the API's
    answer from a file instead.

The output goes to out/site/ by default. To look at it:
    python3 -m http.server -d out/site 8000
The GitHub workflow .github/workflows/website.yml runs this and publishes
the folder with GitHub Pages.
"""
import argparse, base64, hashlib, html, json, os, re, shutil, subprocess, sys, tempfile, urllib.request
from datetime import datetime, timezone

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
FONTS = os.path.join(ROOT, "usb-maker/ui/fonts")

PROFESSOR = [("hello-ink.webp", "professor"), ("waiting-ink.webp", "professor-wait")]
# Icons features.txt may name that build.py makes, not branding/icons/frosted
MADE_ICONS = ("doctor",)

# family, weight, file, unicode ranges kept
LATIN = "U+0000-024F,U+0259,U+02BB-02BC,U+02C6,U+02DA,U+02DC,U+0300-0301,U+0303,U+0309,U+0323,U+1E00-1EFF,U+2000-206F,U+20AC,U+2122,U+2190-2199,U+2212,U+2215,U+2713,U+FEFF"
FONT_LIST = [
    ("Inter", "400", f"{FONTS}/Inter-Regular.otf", LATIN),
    ("Inter", "500", f"{FONTS}/Inter-Medium.otf", LATIN),
    ("Inter", "600 700", f"{FONTS}/Inter-SemiBold.otf", LATIN),
    ("Sora", "600", f"{HERE}/fonts/Sora-SemiBold.otf", "U+0020-007E,U+00A0-00FF,U+2013-2014,U+2018-201D,U+2026"),
    ("Pixelify Sans", "400 700", f"{FONTS}/PixelifySans-Variable.ttf", LATIN),
    ("JetBrains Mono", "400", f"{FONTS}/JetBrainsMono-Regular.ttf", "U+0020-007E,U+00A0-00FF,U+2014,U+2018-201D,U+2026"),
]
FONT_LICENCES = [f"{FONTS}/Inter-copyright.txt", f"{FONTS}/PixelifySans-OFL.txt",
                 f"{FONTS}/JetBrainsMono-copyright.txt", f"{HERE}/fonts/Sora-OFL.txt"]

USB_MAKER = re.compile(r"^Zirah-USB-Maker-([0-9][0-9.]*)-(macos-universal|windows-x64|windows-arm64|linux-x86_64|linux-aarch64)(-setup)?\.(dmg|app\.zip|exe|AppImage|deb)$")
MAC = re.compile(r"^Zirah-for-Mac-([0-9][0-9.]*)\.zip$")
# The Zirah Remote app (from 0.9.12; scripts/publish.sh remote), the same five systems as USB Maker
REMOTE = re.compile(r"^Zirah-Remote-([0-9][0-9.]*)-(macos-universal|windows-x64|windows-arm64|linux-x86_64|linux-aarch64)(-setup)?\.(dmg|app\.zip|exe|AppImage|deb)$")
IMAGE_JSON = re.compile(r"^zirah_([0-9][0-9.]*)_(x86-64|arm64)\.json$")
# The tools' own releases (scripts/publish.sh usb-maker, mac), never "latest"
USB_MAKER_TAG = re.compile(r"^usb-maker-v([0-9]+(?:\.[0-9]+)*)$")
MAC_TAG = re.compile(r"^mac-v([0-9]+(?:\.[0-9]+)*)$")
REMOTE_TAG = re.compile(r"^remote-v([0-9]+(?:\.[0-9]+)*)$")
# A file in a release's folder on SourceForge's mirror (docs/design.md, ".iso downloads", 3)
SF_FILE = re.compile(r"^https://downloads\.sourceforge\.net/project/([a-z0-9-]+)/v([0-9][0-9.]*)/([^/?#]+)$")
# The folder itself, as a description's "mirror" names it (scripts/image-pack.py)
SF_DIR = re.compile(r"^https://downloads\.sourceforge\.net/project/([a-z0-9-]+)/v([0-9][0-9.]*)/$")
# What the mirror carries of a release: the stick downloads and the signed list
MIRRORED = re.compile(r"^(zirah_[0-9][0-9.]*_(x86-64|arm64)\.(json|iso|raw\.zst(\.[0-9]+)?)|SHA256SUMS(\.gpg|\.mldsa)?)$")


def die(msg):
    sys.exit(f"build.py: {msg}")


def need(tool):
    path = shutil.which(tool)
    if not path:
        die(f"{tool} isn't installed (Debian: apt install webp; macOS: brew install webp)")
    return path


def run(*cmd):
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode:
        die(f"{' '.join(cmd)} failed:\n{r.stderr.strip()}")


# ---- Pictures

def pictures(out):
    img = os.path.join(out, "img")
    os.makedirs(img, exist_ok=True)
    cwebp, webpmux = need("cwebp"), need("webpmux")
    for src, name in PROFESSOR:
        path = os.path.join(ROOT, "branding/professor", src)
        shutil.copyfile(path, os.path.join(img, name + ".webp"))
        # The still: the drawing's first frame, for less motion
        run(webpmux, "-get", "frame", "1", path, "-o", os.path.join(img, name + "-still.webp"))
    # The site's own, made small already; og.jpg is the link preview
    for name in sorted(os.listdir(os.path.join(HERE, "pictures"))):
        if name.endswith(".webp") or name == "og.jpg":
            shutil.copyfile(os.path.join(HERE, "pictures", name), os.path.join(img, name))
    # Zirah's logo, the round shield of a zirah, as branding/mark.py writes it: the shield
    # made for small sizes (the site's footer, the tab), the shield as drawn from 40 px up
    # (the site's top bar), and the crest, the helmet in front of it, from 60 px up
    shutil.copyfile(os.path.join(ROOT, "branding/zirah-mark-small.svg"), os.path.join(img, "shield.svg"))
    shutil.copyfile(os.path.join(ROOT, "branding/zirah-mark-small.svg"), os.path.join(out, "favicon.svg"))
    shutil.copyfile(os.path.join(ROOT, "branding/zirah-mark-metal.svg"), os.path.join(img, "shield-metal.svg"))
    shutil.copyfile(os.path.join(ROOT, "branding/zirah-crest.svg"), os.path.join(img, "crest.svg"))
    shutil.copytree(os.path.join(ROOT, "branding/icons/frosted"), os.path.join(img, "icons"), dirs_exist_ok=True)
    doctor_icon(os.path.join(img, "icons", "doctor.svg"), cwebp)


def doctor_icon(path, cwebp):
    """Zirah Doctor's icon as Frosted draws it (src/ui/DoctorIcon.qml): his head,
    from branding/professor/doctor, on a soft mint tile with a faint edge and a
    shadow under it, placed as there. The head is made 112 pixels across and kept
    inside the SVG."""
    with tempfile.TemporaryDirectory() as tmp:
        png, small = os.path.join(tmp, "head.png"), os.path.join(tmp, "head.webp")
        run(need("dwebp"), "-quiet", os.path.join(ROOT, "branding/professor/doctor/icon-head-ink-256.webp"), "-o", png)
        run(cwebp, "-quiet", "-q", "86", "-m", "6", "-metadata", "none", "-resize", "112", "112", png, "-o", small)
        with open(small, "rb") as f:
            head = base64.b64encode(f.read()).decode()
    with open(path, "w") as f:
        f.write('<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" viewBox="0 0 64 64">'
                '<defs><linearGradient id="t" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#DDF7F1"/>'
                '<stop offset="1" stop-color="#9BDACC"/></linearGradient></defs>'
                '<rect x="4" y="6" width="56" height="56" rx="14" fill="#0F172A" fill-opacity=".13"/>'
                '<rect x="4" y="4" width="56" height="56" rx="14" fill="url(#t)"/>'
                '<rect x="4.5" y="4.5" width="55" height="55" rx="13.5" fill="none" stroke="#0F172A" stroke-opacity=".1"/>'
                f'<image x="6.24" y="9.04" width="51.52" height="51.52" xlink:href="data:image/webp;base64,{head}"/></svg>')


# ---- Fonts

def wallpapers(out):
    # The shelf's files as they are, and only those index.json names
    with open(os.path.join(ROOT, "branding/wallpapers/index.json")) as f:
        more = json.load(f).get("more", [])
    src, dest = os.path.join(HERE, "wallpapers"), os.path.join(out, "wallpapers")
    os.makedirs(dest)
    named = set()
    for pic in more:
        for file in pic["files"]:
            path = os.path.join(src, file["name"])
            if not os.path.isfile(path):
                die(f"website/wallpapers/{file['name']} is missing (index.json's {pic['id']})")
            with open(path, "rb") as f:
                data = f.read()
            if len(data) != file["bytes"] or hashlib.sha256(data).hexdigest() != file["sha256"]:
                die(f"website/wallpapers/{file['name']} isn't the file index.json names: Zirah would refuse it")
            shutil.copyfile(path, os.path.join(dest, file["name"]))
            named.add(file["name"])
    extra = sorted(set(n for n in os.listdir(src) if not n.startswith(".")) - named)
    if extra:
        die("website/wallpapers has files index.json doesn't name: " + ", ".join(extra))


def fonts(out):
    dest = os.path.join(out, "fonts")
    os.makedirs(dest, exist_ok=True)
    try:
        from fontTools import subset
        import brotli  # noqa: F401 (WOFF2 needs it)
    except ImportError:
        subset = None
        print("build.py: no fontTools/brotli here, so the fonts go as they are (larger)", file=sys.stderr)
    css = ["/* Made by website/build.py. The fonts' licences are beside them. */"]
    for family, weight, src, ranges in FONT_LIST:
        base = os.path.splitext(os.path.basename(src))[0]
        if subset:
            name, fmt = base + ".woff2", "woff2"
            opts = subset.Options()
            opts.flavor = "woff2"
            opts.layout_features = ["kern", "liga", "calt", "ccmp", "locl", "mark", "mkmk", "tnum", "case"]
            opts.name_IDs = ["*"]
            f = subset.load_font(src, opts)
            s = subset.Subsetter(opts)
            s.populate(unicodes=subset.parse_unicodes(ranges))
            s.subset(f)
            subset.save_font(f, os.path.join(dest, name), opts)
        else:
            name = os.path.basename(src)
            fmt = "opentype" if src.endswith(".otf") else "truetype"
            shutil.copyfile(src, os.path.join(dest, name))
        css.append(f'@font-face {{ font-family: "{family}"; src: url(fonts/{name}) format("{fmt}"); '
                   f'font-weight: {weight}; font-display: swap; unicode-range: {ranges}; }}')
    for lic in FONT_LICENCES:
        shutil.copyfile(lic, os.path.join(dest, os.path.basename(lic)))
    with open(os.path.join(out, "fonts.css"), "w") as f:
        f.write("\n".join(css) + "\n")


# ---- The release

def get(url, token=None, as_json=True):
    req = urllib.request.Request(url, headers={"User-Agent": "zirah-website-build",
                                               "Accept": "application/vnd.github+json" if as_json else "*/*"})
    if token and url.startswith("https://api.github.com/"):
        req.add_header("Authorization", f"Bearer {token}")
    with urllib.request.urlopen(req, timeout=60) as r:
        body = r.read()
    return json.loads(body) if as_json else body


def shown(r):
    """A release people may see: published, not a draft or pre-release."""
    return not (r.get("draft") or r.get("prerelease")) and r.get("published_at")


def uploaded(r):
    return {a["name"]: a for a in r.get("assets", []) if a.get("state", "uploaded") == "uploaded"}


def has_images(r):
    return any(IMAGE_JSON.match(a.get("name", "")) for a in r.get("assets", []))


def tool(listing, files_re, tag_re):
    """A tool's newest builds: USB Maker's or Zirah for Mac's, from its own
    releases (tag usb-maker-v<version>, mac-v<version>, from 0.9.9) or the
    image releases that carried it (0.9.8 and older). The highest version
    wins; at the same version its own release does. Returns (version, the
    release, {name: asset} of that version's files), or None."""
    best = None
    for r in listing:
        if not shown(r):
            continue
        m = tag_re.match(r.get("tag_name", ""))
        if not m and not has_images(r):
            continue  # the update channels' releases, another tool's
        files = {}
        for n, a in uploaded(r).items():
            f = files_re.match(n)
            if f and (not m or f.group(1) == m.group(1)):
                files.setdefault(f.group(1), {})[n] = a
        for v, fs in files.items():
            key = (tuple(int(x) for x in v.split(".") if x), bool(m), r["published_at"])
            if best is None or key > best[0]:
                best = (key, v, r, fs)
    return best and best[1:]


def release(repo, listing, token):
    """The newest published, finished-or-beta release that carries images,
    in the shape site.js reads; None when there's none. USB Maker and Zirah
    for Mac come from their own releases (tool()); "files", every file of the
    image release, lists theirs as well, as when the image release carried them."""
    best = None
    for r in listing:
        if not shown(r) or not has_images(r):
            continue
        if best is None or r["published_at"] > best["published_at"]:
            best = r
    if best is None:
        return None
    um_found, mac_found = tool(listing, USB_MAKER, USB_MAKER_TAG), tool(listing, MAC, MAC_TAG)
    rm_found = tool(listing, REMOTE, REMOTE_TAG)
    assets = {n: a for n, a in uploaded(best).items() if not (USB_MAKER.match(n) or MAC.match(n) or REMOTE.match(n))}
    for found in (um_found, mac_found, rm_found):
        if found:
            assets.update(found[2])
    url = lambda n: assets[n]["browser_download_url"]
    infos, name, stage = [], None, None
    for n in sorted(assets):
        m = IMAGE_JSON.match(n)
        if not m:
            continue
        info = json.loads(get(url(n), as_json=False))
        if info.get("version") != m.group(1) or info.get("arch") != m.group(2):
            die(f"{n} in {best['tag_name']} names {info.get('version')} {info.get('arch')}")
        infos.append((n, info))
        name, stage = name or info.get("name"), stage or info.get("stage")
    # The release's folder on SourceForge: a description's "mirror", or a file it names there
    mirror = None
    for n, info in infos:
        f = SF_DIR.match(info["mirror"]) if isinstance(info.get("mirror"), str) else None
        if f and f.group(2) == info["version"]:
            mirror = mirror or (f.group(1), f.group(2))
        elif info.get("mirror"):
            die(f"{n} in {best['tag_name']} names a mirror that isn't its SourceForge folder: {info['mirror']}")
        for u in (info.get("iso") or {}).get("urls") or []:
            f = SF_FILE.match(u) if isinstance(u, str) else None
            if f and f.group(2) == info["version"]:
                mirror = mirror or (f.group(1), f.group(2))
    sf = lambda n: f"https://downloads.sourceforge.net/project/{mirror[0]}/v{mirror[1]}/{n}"
    images, elsewhere = [], {}
    for n, info in infos:
        iso = info.get("iso")
        if iso:
            # From 0.9.12: the .iso, from its first address, or from the release
            urls = [u for u in iso.get("urls") or [] if isinstance(u, str) and u.startswith("https://")]
            if iso.get("urls") and not urls:
                die(f"{n} in {best['tag_name']} names no https:// address for {iso['name']}")
            here = iso["name"] in assets
            if not urls and not here:
                die(f"{best['tag_name']} lacks {iso['name']}, which {n} names")
            where = urls[0] if urls else url(iso["name"])
            size = assets[iso["name"]]["size"] if here else iso["size"]
            on_sf = bool(SF_FILE.match(where))
            got = {"name": iso["name"], "size": size, "url": where, "from": "SourceForge" if on_sf else "GitHub" if here and where == url(iso["name"]) else ""}
            # The other place it's in, if any: "or from SourceForge" beneath the main link
            also = None
            if here and where != url(iso["name"]):
                also = {"from": "GitHub", "url": url(iso["name"])}
            elif not on_sf and mirror:
                also = {"from": "SourceForge", "url": sf(iso["name"])}
            if not here:
                elsewhere[iso["name"]] = got
            images.append({"arch": info["arch"], "version": info["version"], "iso": True, "files": [got], "also": also})
            continue
        # 0.9.11 and older: the .raw.zst, or its parts
        pieces = [p["name"] for p in info.get("parts") or []] or [info["zst"]["name"]]
        missing = [p for p in pieces if p not in assets]
        if missing:
            die(f"{best['tag_name']} lacks {', '.join(missing)}, which {n} names")
        images.append({"arch": info["arch"], "version": info["version"], "raw": info["raw"]["size"],
                       "files": [{"name": p, "size": assets[p]["size"], "url": url(p)} for p in pieces]})
    um, um_version = [], None
    for n in sorted(assets):
        m = USB_MAKER.match(n)
        if m:
            um_version = um_version or m.group(1)
            um.append({"system": m.group(2), "kind": "setup" if m.group(3) else m.group(4),
                       "name": n, "size": assets[n]["size"], "url": url(n)})
    # Zirah for Mac (mac/scripts/build.sh --zip), when there's one
    mac = None
    for n in sorted(assets):
        m = MAC.match(n)
        if m:
            mac = {"version": m.group(1), "name": n, "size": assets[n]["size"], "url": url(n)}
    # Zirah Remote, from its newest release (remote-v...): one line for each system, as USB Maker
    rm, rm_version = [], None
    for n in sorted(assets):
        m = REMOTE.match(n)
        if m:
            rm_version = rm_version or m.group(1)
            rm.append({"system": m.group(2), "kind": "setup" if m.group(3) else m.group(4),
                       "name": n, "size": assets[n]["size"], "url": url(n)})
    for what, found in (("USB Maker", um_found), ("Zirah for Mac", mac_found), ("Zirah Remote", rm_found)):
        print(f"build.py: {what} {found[0]} from {found[1]['tag_name']}" if found else f"build.py: no {what} in any release")
    if mirror:
        print(f"build.py: mirror on SourceForge ({mirror[0]}, v{mirror[1]})" + (f"; only there: {', '.join(sorted(elsewhere))}" if elsewhere else ""))
    # Every file: the release's own, and those only elsewhere (x86-64's .iso on SourceForge)
    files = [{"name": n, "size": a["size"], "url": a["browser_download_url"]} for n, a in assets.items()]
    if mirror:
        for f in files:
            f["from"] = "GitHub"
            if MIRRORED.match(f["name"]):
                f["mirror"] = sf(f["name"])
    files += [{"name": n, "size": f["size"], "url": f["url"], "from": f["from"]} for n, f in elsewhere.items()]
    return {
        "tag": best["tag_name"], "name": name or best.get("name") or best["tag_name"], "stage": stage,
        "published": best["published_at"], "url": best["html_url"], "images": images,
        "usbMaker": {"version": um_version, "files": um},
        "mac": mac,
        "remote": {"version": rm_version, "files": rm},
        "mirror": f"https://sourceforge.net/projects/{mirror[0]}/files/v{mirror[1]}/" if mirror else None,
        "files": sorted(files, key=lambda f: f["name"]),
    }


def help_words(folder):
    """The help page's other languages (help/words), each with the pictures' names that the
    desktop has in that language: people read the same words to each other."""
    with open(os.path.join(folder, "pictures.json")) as f:
        pictures = {p["id"]: p["name"] for p in json.load(f)}
    words = os.path.join(folder, "words")
    for n in sorted(os.listdir(words)):
        with open(os.path.join(words, n), encoding="utf-8") as f:
            texts = json.load(f)
        # (a few, "camera" for one, other apps say as well: those are in another file)
        desktop, there = {}, os.path.join(HERE, "../src/language/translations", n[:-5])
        for part in sorted(os.listdir(there), key=lambda x: x == "friend.json"):
            if part.endswith(".json"):
                with open(os.path.join(there, part), encoding="utf-8") as f:
                    desktop.update(json.load(f))
        names = {i: desktop[name] for i, name in pictures.items() if desktop.get(name)}
        with open(os.path.join(words, n), "w", encoding="utf-8") as f:
            json.dump({"texts": texts, "names": names}, f, ensure_ascii=False, separators=(",", ":"))


def meeting_point():
    """The address of the meeting point (website/help/where.js), for the help
    page's Content-Security-Policy: the page may open that one and no other."""
    with open(os.path.join(HERE, "help/where.js")) as f:
        m = re.findall(r'^export const MEETING = "(wss?://[\w.-]+(?::[0-9]{1,5})?/[\w./-]*)";$', f.read(), re.M)
    if len(m) != 1:
        die("website/help/where.js has no MEETING address that fits")
    return m[0]


def fingerprints():
    keys = {}
    with open(os.path.join(ROOT, "keys/release/FINGERPRINTS")) as f:
        for line in f:
            k, _, v = line.strip().partition("=")
            keys[k] = v
    gpg = keys.get("GPG_FPR", "")
    if not re.fullmatch(r"[0-9A-F]{40}", gpg) or not re.fullmatch(r"[0-9a-f]{64}", keys.get("MLDSA_SHA256", "")):
        die("keys/release/FINGERPRINTS lacks GPG_FPR or MLDSA_SHA256")
    gpg = " ".join(gpg[i:i + 4] for i in range(0, 40, 4))
    return gpg[:24] + " " + gpg[24:], keys["MLDSA_SHA256"]


# ---- Pages

# A tab's icon on the home page, from branding/icons/frosted
SHOT_ICONS = {"looks": "appearance", "ai": "ai", "lockers": "containers", "windows": "installer", "together": "whiteboard",
              "help": "friend", "safety": "security", "jobs": "jobs", "everyday": "search"}


def screenshots():
    """website/screenshots.txt as the home page's tabs: a button for each, and
    its panel with the first picture big, its words beside it, and every
    picture as a thumbnail under it.
    Each thumbnail is a link to its picture, so without scripts it still shows."""
    tabs = []
    with open(os.path.join(HERE, "screenshots.txt")) as f:
        for number, line in enumerate(f, 1):
            line = line.strip()
            if not line or line.startswith("# "):
                continue
            parts = [p.strip() for p in line.removeprefix("## ").split(" | ")]
            if line.startswith("## ") and len(parts) == 4:
                if not os.path.isfile(os.path.join(ROOT, "branding/icons/frosted", SHOT_ICONS.get(parts[0], "?") + ".svg")):
                    die(f"screenshots.txt:{number}: the tab {parts[0]} has no icon in SHOT_ICONS")
                tabs.append((*parts, []))
            elif not line.startswith("#") and len(parts) == 4 and tabs:
                for kind in ("s", "t"):
                    if not os.path.isfile(os.path.join(HERE, "pictures", f"{kind}-{parts[0]}.webp")):
                        die(f"screenshots.txt:{number}: website/pictures/{kind}-{parts[0]}.webp is missing")
                tabs[-1][4].append(parts)
            else:
                die(f"screenshots.txt:{number}: {line!r} isn't a tab or a picture")
    e = html.escape
    bar, panels = [], []
    for i, (tid, name, heading, about, pics) in enumerate(tabs):
        first = i == 0
        chosen = ' aria-selected="true"' if first else ' aria-selected="false" tabindex="-1"'
        bar.append(f'<button type="button" role="tab" id="tab-{tid}" aria-controls="shots-{tid}"{chosen}>'
                   f'<img src="img/icons/{SHOT_ICONS[tid]}.svg" alt="" width="24" height="24">{e(name)}</button>')
        thumbs = ""
        for j, (pic, title, text, alt) in enumerate(pics):
            shown = ' aria-current="true"' if j == 0 else ""
            thumbs += (f'<li><a href="img/s-{pic}.webp" data-title="{e(title)}" data-text="{e(text)}" data-alt="{e(alt)}"{shown}>'
                       f'<img src="img/t-{pic}.webp" alt="" width="320" height="200" loading="lazy"><span class="sr">{e(title)}</span></a></li>')
        pic, title, text, alt = pics[0]
        panels.append(f'<div class="panel" role="tabpanel" id="shots-{tid}" aria-labelledby="tab-{tid}"{"" if first else " hidden"}>'
                      f'<figure class="shot"><img data-big src="img/s-{pic}.webp" width="1600" height="1000" alt="{e(alt)}" loading="lazy"></figure>'
                      f'<div class="side"><h3>{e(heading)}</h3><p class="about">{e(about)}</p>'
                      f'<p class="cap" aria-live="polite"><b data-title>{e(title)}</b> <span data-text>{e(text)}</span></p></div>'
                      f'<ul class="thumbs" aria-label="{e(heading)}: {len(pics)} pictures">{thumbs}</ul></div>')
    return "".join(bar), "\n".join(panels)


def features():
    """website/features.txt as the groups of features.html, each a section that
    opens (one at a time; the first is open), and how many features there are."""
    groups = []
    with open(os.path.join(HERE, "features.txt")) as f:
        for number, line in enumerate(f, 1):
            line = line.strip()
            if not line or line.startswith("# "):
                continue
            parts = [p.strip() for p in line.removeprefix("## ").split(" | ")]
            if line.startswith("## ") and len(parts) == 4:
                groups.append((*parts, []))
            elif not line.startswith("#") and len(parts) in (3, 4) and groups:
                if parts[0] not in MADE_ICONS and not os.path.exists(os.path.join(ROOT, "branding/icons/frosted", parts[0] + ".svg")):
                    die(f"features.txt:{number}: there's no icon called {parts[0]}")
                groups[-1][4].append(parts + [""] * (4 - len(parts)))
            else:
                die(f"features.txt:{number}: {line!r} isn't a group or a feature")
    e = html.escape
    body = []
    for n, (gid, colour, title, sub, items) in enumerate(groups):
        rows = ""
        for icon, name, text, tag in items:
            mark = f" <em>{e(tag)}</em>" if tag else ""
            rows += (f'<li data-tag="{e(tag)}"><img src="img/icons/{icon}.svg" alt="" width="44" height="44" loading="lazy">'
                     f'<div><h3>{e(name)}{mark}</h3><p>{e(text)}</p></div></li>')
        opened = " open" if n == 0 else ""
        body.append(f'<details class="group" name="groups" id="{gid}" style="--c: var(--{colour})"{opened}>'
                    f'<summary><span class="gh"><h2>{e(title)}</h2><small>{e(sub)}</small></span><span class="n">{len(items)}</span></summary>'
                    f'<ul>{rows}</ul></details>')
    return "\n".join(body), sum(len(g[4]) for g in groups)


def part(name):
    with open(os.path.join(HERE, "parts", name + ".html")) as f:
        return f.read().strip()


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--out", default=os.path.join(ROOT, "out/site"))
    ap.add_argument("--repo", default=os.environ.get("GITHUB_REPOSITORY", "shafqatu/Zirah"))
    ap.add_argument("--base-url", default="https://zirah.org/", help="where the site is served (default https://zirah.org/)")
    # Off, so that nothing publishes the help page by chance: the meeting point has to
    # have a wss:// address first, and the user has to say so
    ap.add_argument("--help-page", action="store_true", help="the page for a friend without Zirah too (website.yml publishes it)")
    g = ap.add_mutually_exclusive_group()
    g.add_argument("--offline", action="store_true", help="no release (nothing is fetched)")
    g.add_argument("--releases", help="GitHub's list of releases, as JSON, instead of asking the API")
    a = ap.parse_args()
    if not re.fullmatch(r"[\w.-]+/[\w.-]+", a.repo):
        die(f"--repo {a.repo!r} isn't OWNER/NAME")
    owner, name = a.repo.split("/")
    base = a.base_url
    base = base if base.endswith("/") else base + "/"
    repo_url = f"https://github.com/{a.repo}"
    token = os.environ.get("GITHUB_TOKEN") or os.environ.get("GH_TOKEN")

    if a.offline:
        rel = None
    else:
        try:
            if a.releases:
                with open(a.releases) as f:
                    listing = json.load(f)
            else:
                # (the tools' releases stay, so the list grows: every page of it)
                listing = []
                for page in range(1, 11):
                    got = get(f"https://api.github.com/repos/{a.repo}/releases?per_page=100&page={page}", token)
                    listing += got
                    if len(got) < 100:
                        break
            rel = release(a.repo, listing, token)
        except OSError as e:
            die(f"couldn't read the releases ({e}); --offline builds without them")

    out = os.path.abspath(a.out)
    if os.path.exists(out):
        shutil.rmtree(out)
    os.makedirs(out)
    pictures(out)
    wallpapers(out)
    fonts(out)
    gpg, mldsa = fingerprints()
    data = {"repoUrl": repo_url, "built": datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%MZ"), "release": rel}
    blob = json.dumps(data, ensure_ascii=False, separators=(",", ":")).replace("<", "\\u003c")
    fills = {"release_json": f'<script type="application/json" id="release-data">{blob}</script>',
             "repo_url": html.escape(repo_url), "base_url": html.escape(base),
             "gpg_fpr": gpg, "mldsa_sha256": mldsa, "nav": part("nav"), "footer": part("footer")}
    fills["screenshot_tabs"], fills["screenshot_panels"] = screenshots()
    fills["features"], count = features()
    fills["feature_count"] = str(count)
    if a.help_page:
        fills["meeting_point"] = html.escape(meeting_point())
        shutil.copytree(os.path.join(HERE, "help"), os.path.join(out, "help"), ignore=shutil.ignore_patterns(".*"))
        help_words(os.path.join(out, "help"))
    # Each page asks for its fonts, styles, script and tab icon by what's in them
    # (site.css?v=…): GitHub Pages lets a browser keep them for 10 minutes, and a
    # browser that kept the last ones mustn't draw a new page with old styles
    def stamp(path):
        with open(path, "rb") as f:
            return hashlib.sha256(f.read()).hexdigest()[:10]
    stamps = {"fonts.css": stamp(os.path.join(out, "fonts.css")), "favicon.svg": stamp(os.path.join(out, "favicon.svg")),
              "site.css": stamp(os.path.join(HERE, "site.css")), "site.js": stamp(os.path.join(HERE, "site.js")),
              "computers.js": stamp(os.path.join(HERE, "computers.js"))}
    for n in sorted(os.listdir(HERE)):
        if n == "help.html" and not a.help_page:
            continue
        src = os.path.join(HERE, n)
        if n.endswith(".html"):
            with open(src) as f:
                page = f.read()
            for _ in range(2):  # the top bar and the footer have {{repo_url}} in them
                page = re.sub(r"\{\{(\w+)\}\}", lambda m: fills[m.group(1)], page)
            page = page.replace(f'<a href="{n}">', f'<a href="{n}" aria-current="page">')
            page = page.replace(f'<a class="btn primary" href="{n}">', f'<a class="btn primary" href="{n}" aria-current="page">')
            page = re.sub(r'(href|src)="(fonts\.css|site\.css|site\.js|computers\.js|favicon\.svg)"',
                          lambda m: f'{m.group(1)}="{m.group(2)}?v={stamps[m.group(2)]}"', page)
            with open(os.path.join(out, n), "w") as f:
                f.write(page)
        elif n.endswith((".css", ".js")):
            shutil.copyfile(src, os.path.join(out, n))
    with open(os.path.join(out, ".nojekyll"), "w"):
        pass
    total = sum(os.path.getsize(os.path.join(d, f)) for d, _, fs in os.walk(out) for f in fs)
    print(f"Built {out} ({total / 1e6:.1f} MB): " + (f"{rel['name']} ({rel['tag']}), "
          f"{len(rel['images'])} image(s), {len(rel['usbMaker']['files'])} USB Maker file(s)" if rel else "no release"))


if __name__ == "__main__":
    main()
