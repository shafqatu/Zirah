#!/usr/bin/env python3
# Zirah's Firefox add-ons as Mozilla signed them (legal check, 21 Dec 2026:
# Firefox wants signed add-ons, and Zirah turned the check off).
#
# This folder keeps, for each add-on, the copy addons.mozilla.org signed
# (unlisted: signed, not listed in the store): <id>.xpi and <id>.json.
# scripts/firefox-sign.py puts them here; the image build runs this:
#
#   use_signed.py /usr/share/zirah/firefox   (under DESTDIR)
#
# Each add-on the build made is swapped for its signed copy when their files
# are the same (the signature's META-INF/ aside). When every add-on is
# signed, Firefox checks signatures (zirah.cfg); when one isn't (a change
# since it was signed), the folder gets unsigned.txt saying which, and
# Firefox leaves the check off, as before. A release build (ZIRAH_BUILD_KIND
# =release) stops instead, unless ZIRAH_ALLOW_UNSIGNED_ADDONS=1.
import hashlib, json, os, sys, zipfile  # (python3-minimal: no shutil in the image build)

HERE = os.path.dirname(os.path.abspath(__file__))
SIGNATURE_FILES = ("META-INF/mozilla.rsa", "META-INF/cose.sig")


def content(xpi):
    """What an add-on is made of: its files and their bytes, not the zip's own
    details (times, order) and not the signature (META-INF/)."""
    h = hashlib.sha256()
    with zipfile.ZipFile(xpi) as z:
        for name in sorted(n for n in z.namelist() if not n.startswith("META-INF/") and not n.endswith("/")):
            h.update(name.encode() + b"\0" + hashlib.sha256(z.read(name)).digest())
    return h.hexdigest()


def manifest(xpi):
    with zipfile.ZipFile(xpi) as z:
        m = json.loads(z.read("manifest.json"))
    gecko = (m.get("browser_specific_settings") or m.get("applications") or {}).get("gecko", {})
    return gecko.get("id", ""), m.get("version", "")


def is_signed(xpi):
    with zipfile.ZipFile(xpi) as z:
        names = set(z.namelist())
    return any(s in names for s in SIGNATURE_FILES)


def main():
    if len(sys.argv) != 2:
        sys.exit("use_signed.py FOLDER-WITH-XPIS")
    folder = sys.argv[1]
    unsigned = []
    for name in sorted(os.listdir(folder)):
        if not name.endswith(".xpi"):
            continue
        path = os.path.join(folder, name)
        addon, version = manifest(path)
        signed = os.path.join(HERE, f"{addon}.xpi")
        if addon and os.path.isfile(signed) and is_signed(signed) and content(signed) == content(path):
            with open(signed, "rb") as a, open(path, "wb") as b:
                b.write(a.read())
            print(f"  {name}: {addon} {version}, signed by Mozilla")
            continue
        why = "never signed" if not os.path.isfile(signed) else "changed since it was signed (raise its version, then scripts/firefox-sign.sh)"
        unsigned.append(f"{name} {addon} {version}: {why}")
    note = os.path.join(folder, "unsigned.txt")
    if not unsigned:
        if os.path.exists(note):
            os.remove(note)
        print("  every add-on is signed: Firefox checks signatures")
        return
    with open(note, "w", encoding="utf-8") as f:
        f.write("Add-ons Mozilla hasn't signed; while this file is here Firefox doesn't check signatures (zirah.cfg):\n")
        f.write("".join(u + "\n" for u in unsigned))
    for u in unsigned:
        print(f"  NOT SIGNED: {u}", file=sys.stderr)
    if os.environ.get("ZIRAH_BUILD_KIND") == "release" and os.environ.get("ZIRAH_ALLOW_UNSIGNED_ADDONS") != "1":
        sys.exit("A release needs Mozilla-signed add-ons (scripts/firefox-sign.sh), or ZIRAH_ALLOW_UNSIGNED_ADDONS=1")


if __name__ == "__main__":
    main()
