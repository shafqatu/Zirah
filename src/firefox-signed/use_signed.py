#!/usr/bin/env python3
# Zirah's Firefox add-ons as Mozilla signed them (legal check, 21 Dec 2026:
# Firefox wants signed add-ons, and Zirah turned the check off).
#
# This folder keeps, for each add-on, the copy addons.mozilla.org signed
# (unlisted: signed, not listed in the store): <id>.xpi and <id>.json.
# scripts/firefox-sign.py puts them here; the image build runs this:
#
#   use_signed.py /usr/share/zirah/firefox POLICIES   (both under DESTDIR)
#
# Each add-on the build made is swapped for its signed copy when their files
# are the same (the signature's META-INF/ aside). Then Firefox's enterprise
# policies (policies.json here: Zirah's settings for Firefox and its four
# add-ons) are written to POLICIES, Firefox's distribution/policies.json.
# When every add-on is signed, they keep Firefox checking signatures; when
# one isn't (a change since it was signed), the folder gets unsigned.txt
# saying which, and the policies turn the check off for that development
# build. A release build (ZIRAH_BUILD_KIND=release) stops instead, unless
# ZIRAH_ALLOW_UNSIGNED_ADDONS=1. (The policies are written here, not kept in
# mkosi.extra, because mkosi copies its extra trees after the build's files.)
import hashlib, json, os, sys, zipfile  # (python3-minimal: no shutil in the image build)

HERE = os.path.dirname(os.path.abspath(__file__))
SIGNATURE_FILES = ("META-INF/mozilla.rsa", "META-INF/cose.sig")


def files(xpi):
    """Each file of an add-on and its SHA-256, without the signature (META-INF/)
    and the zip's own details (times, order). AMO writes manifest.json out
    again when it signs (the same JSON, spaced its own way), so that one is
    compared by what it says, not by its bytes."""
    out = {}
    with zipfile.ZipFile(xpi) as z:
        for name in z.namelist():
            if name.startswith("META-INF/") or name.endswith("/"):
                continue
            data = z.read(name)
            if name == "manifest.json":
                data = json.dumps(json.loads(data), sort_keys=True, separators=(",", ":"), ensure_ascii=False).encode()
            out[name] = hashlib.sha256(data).hexdigest()
    return out


def content(xpi):
    """What an add-on is made of: its files and their bytes (files())."""
    h = hashlib.sha256()
    for name, digest in sorted(files(xpi).items()):
        h.update(name.encode() + b"\0" + bytes.fromhex(digest))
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


def write_policies(dest, checked):
    """Firefox's enterprise policies, with the signature check on or off."""
    with open(os.path.join(HERE, "policies.json"), encoding="utf-8") as f:
        data = json.load(f)
    data["policies"]["Preferences"]["xpinstall.signatures.required"] = {"Value": checked, "Status": "locked"}
    os.makedirs(os.path.dirname(dest), exist_ok=True)
    with open(dest, "w", encoding="utf-8") as f:
        json.dump(data, f, indent=2, ensure_ascii=False)
        f.write("\n")
    os.chmod(dest, 0o644)


def main():
    if len(sys.argv) != 3:
        sys.exit("use_signed.py FOLDER-WITH-XPIS POLICIES-JSON")
    folder, policies = sys.argv[1], sys.argv[2]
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
    write_policies(policies, checked=not unsigned)
    note = os.path.join(folder, "unsigned.txt")
    if not unsigned:
        if os.path.exists(note):
            os.remove(note)
        print("  every add-on is signed: Firefox checks signatures")
        return
    with open(note, "w", encoding="utf-8") as f:
        f.write("Add-ons Mozilla hasn't signed, so this build's Firefox doesn't check signatures (policies.json):\n")
        f.write("".join(u + "\n" for u in unsigned))
    for u in unsigned:
        print(f"  NOT SIGNED: {u}", file=sys.stderr)
    if os.environ.get("ZIRAH_BUILD_KIND") == "release" and os.environ.get("ZIRAH_ALLOW_UNSIGNED_ADDONS") != "1":
        sys.exit("A release needs Mozilla-signed add-ons (scripts/firefox-sign.sh), or ZIRAH_ALLOW_UNSIGNED_ADDONS=1")


if __name__ == "__main__":
    main()
