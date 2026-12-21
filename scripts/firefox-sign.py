#!/usr/bin/env python3
# Has addons.mozilla.org (AMO) sign Zirah's Firefox add-ons, unlisted (signed
# but not listed in the store), and keeps the signed copies in
# src/firefox-signed/, where the image build takes them (use_signed.py there).
# scripts/firefox-sign.sh builds the add-ons and runs this; by hand:
#
#   AMO_JWT_ISSUER=user:… AMO_JWT_SECRET=… scripts/firefox-sign.py ADDON.xpi…
#
# The key and secret are your own AMO API credentials
# (https://addons.mozilla.org/developers/addon/api/key/), read only from the
# environment and never written anywhere. An add-on whose files match its
# signed copy is left alone. AMO takes each version number once: an add-on
# that changed needs a higher "version" in its manifest.json first.
import base64, hashlib, hmac, importlib.util, json, os, secrets, shutil, sys, tempfile, time
import urllib.error, urllib.request, uuid, zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
STORE = os.path.join(ROOT, "src", "firefox-signed")
API = os.environ.get("AMO_API", "https://addons.mozilla.org/api/v5")
spec = importlib.util.spec_from_file_location("use_signed", os.path.join(STORE, "use_signed.py"))
us = importlib.util.module_from_spec(spec)
spec.loader.exec_module(us)


def b64(b):
    return base64.urlsafe_b64encode(b).rstrip(b"=").decode()


def token():
    key = os.environ.get("AMO_JWT_ISSUER") or os.environ.get("WEB_EXT_API_KEY")
    secret = os.environ.get("AMO_JWT_SECRET") or os.environ.get("WEB_EXT_API_SECRET")
    if not key or not secret:
        sys.exit("Set AMO_JWT_ISSUER and AMO_JWT_SECRET (your AMO API key and secret: "
                 "https://addons.mozilla.org/developers/addon/api/key/)")
    now = int(time.time())
    head = b64(json.dumps({"alg": "HS256", "typ": "JWT"}).encode())
    body = b64(json.dumps({"iss": key, "jti": secrets.token_hex(16), "iat": now, "exp": now + 60}).encode())
    sig = b64(hmac.new(secret.encode(), f"{head}.{body}".encode(), hashlib.sha256).digest())
    return f"{head}.{body}.{sig}"


def call(method, url, data=None, form=None, raw=False):
    if not url.startswith("http"):
        url = API + url
    headers = {"Authorization": f"JWT {token()}", "Accept": "application/json"}
    body = None
    if form is not None:
        boundary = uuid.uuid4().hex
        parts = []
        for k, v in form.items():
            if isinstance(v, tuple):
                fname, content = v
                parts.append(f'--{boundary}\r\nContent-Disposition: form-data; name="{k}"; filename="{fname}"\r\n'
                             f"Content-Type: application/x-xpinstall\r\n\r\n".encode() + content + b"\r\n")
            else:
                parts.append(f'--{boundary}\r\nContent-Disposition: form-data; name="{k}"\r\n\r\n{v}\r\n'.encode())
        body = b"".join(parts) + f"--{boundary}--\r\n".encode()
        headers["Content-Type"] = f"multipart/form-data; boundary={boundary}"
    elif data is not None:
        body = json.dumps(data).encode()
        headers["Content-Type"] = "application/json"
    # A dropped connection or a busy AMO (5xx) is tried again, a few times,
    # for asking only: a send isn't repeated (it could arrive twice)
    tries = 6 if method == "GET" else 1
    for n in range(1, tries + 1):
        headers["Authorization"] = f"JWT {token()}"   # a fresh one: each lasts a minute
        req = urllib.request.Request(url, data=body, method=method, headers=headers)
        try:
            with urllib.request.urlopen(req, timeout=120) as r:
                out = r.read()
                return out if raw else json.loads(out or b"{}")
        except urllib.error.HTTPError as e:
            if e.code == 404 and method == "GET" and not raw:
                return None
            if e.code < 500 or n == tries:
                sys.exit(f"AMO said {e.code} to {method} {url}: {e.read()[:600].decode(errors='replace')}")
            why = f"AMO said {e.code}"
        except (urllib.error.URLError, ConnectionError, TimeoutError) as e:
            why = str(getattr(e, "reason", e))
            if n == tries:
                sys.exit(f"Couldn't reach addons.mozilla.org ({why}). Run this again: what AMO "
                         "already has is fetched, not sent again")
        print(f"  ({why}; trying again)", flush=True)
        time.sleep(5 * n)


def wait(what, url, done, every=5, limit=1800):
    # Says what it waits for, and again each minute, so a slow AMO doesn't look like a hang
    start, told = time.time(), -1
    while True:
        r = call("GET", url)
        if done(r):
            return r
        mins = int(time.time() - start) // 60
        if mins != told:
            print(f"  AMO is {what}" + (f" ({mins} min so far)" if mins else "") + "…", flush=True)
            told = mins
        if time.time() - start > limit:
            sys.exit(f"AMO hasn't finished {what} after {limit // 60} minutes; run this again later")
        time.sleep(every)


def refused(signed, sent):
    """Why a file AMO sent back isn't the add-on we sent with a signature, or ""."""
    try:
        if not us.is_signed(signed):
            with zipfile.ZipFile(signed) as z:
                return "it has no Mozilla signature (META-INF/ holds: " + \
                    (", ".join(n for n in z.namelist() if n.startswith("META-INF/")) or "nothing") + ")"
    except zipfile.BadZipFile:
        with open(signed, "rb") as f:
            return f"it isn't an add-on at all (it starts {f.read(60)!r})"
    a, b = us.files(signed), us.files(sent)
    diff = [f"{n} added" for n in sorted(a.keys() - b.keys())] + \
           [f"{n} missing" for n in sorted(b.keys() - a.keys())] + \
           [f"{n} changed" for n in sorted(a.keys() & b.keys()) if a[n] != b[n]]
    return "its files differ from ours: " + ", ".join(diff) if diff else ""


def sign(xpi):
    addon, version = us.manifest(xpi)
    if not addon or not version:
        sys.exit(f"{xpi}: no add-on ID (browser_specific_settings.gecko.id) or version in manifest.json")
    have = os.path.join(STORE, f"{addon}.xpi")
    content = us.content(xpi)
    if os.path.isfile(have) and us.is_signed(have) and us.content(have) == content:
        print(f"{addon} {version}: already signed")
        return
    # AMO takes each version number once: a version it already has (an earlier
    # run that stopped after sending) is fetched, not sent again
    if call("GET", f"/addons/addon/{addon}/versions/{version}/") is None:
        print(f"{addon} {version}: sending to addons.mozilla.org (unlisted)", flush=True)
        up = call("POST", "/addons/upload/", form={"upload": (os.path.basename(xpi), open(xpi, "rb").read()), "channel": "unlisted"})
        up = wait("checking it", f"/addons/upload/{up['uuid']}/", lambda r: r and r.get("processed"))
        if not up.get("valid"):
            msgs = [m.get("message", "") for m in (up.get("validation") or {}).get("messages", []) if m.get("type") == "error"]
            sys.exit(f"{addon}: AMO's checks failed: " + "; ".join(msgs[:8]))
        if call("GET", f"/addons/addon/{addon}/") is None:
            call("POST", "/addons/addon/", data={"version": {"upload": up["uuid"]}})
        else:
            call("POST", f"/addons/addon/{addon}/versions/", data={"upload": up["uuid"]})
    else:
        print(f"{addon} {version}: addons.mozilla.org has it already; fetching its signed copy", flush=True)
    v = wait("signing it", f"/addons/addon/{addon}/versions/{version}/",
             lambda r: r and (r.get("file") or {}).get("status") in ("public", "disabled"))
    if v["file"]["status"] != "public":
        sys.exit(f"{addon} {version}: AMO didn't sign it (status {v['file']['status']})")
    signed = call("GET", v["file"]["url"], raw=True)
    with tempfile.NamedTemporaryFile(suffix=".xpi", delete=False) as t:
        t.write(signed)
    why = refused(t.name, xpi)
    if why:
        # Kept for a look (it's this add-on's own code, as AMO sent it back)
        bad = os.path.join(os.path.dirname(os.path.abspath(xpi)), "refused")
        os.makedirs(bad, exist_ok=True)
        shutil.move(t.name, os.path.join(bad, f"{addon}.xpi"))
        sys.exit(f"{addon} {version}: the file AMO sent back wasn't kept: {why}.\n"
                 f"  It's in {os.path.relpath(os.path.join(bad, addon + '.xpi'), ROOT)}")
    shutil.move(t.name, have)
    os.chmod(have, 0o644)
    with open(os.path.join(STORE, f"{addon}.json"), "w", encoding="utf-8") as f:
        json.dump({"id": addon, "version": version, "content": content,
                   "signed": time.strftime("%Y-%m-%d", time.gmtime())}, f, indent=1)
        f.write("\n")
    print(f"{addon} {version}: signed, kept in src/firefox-signed/{addon}.xpi")


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__ or "firefox-sign.py ADDON.xpi…")
    for xpi in sys.argv[1:]:
        sign(xpi)


if __name__ == "__main__":
    main()
