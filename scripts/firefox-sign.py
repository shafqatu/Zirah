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
import urllib.error, urllib.request, uuid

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
    req = urllib.request.Request(url, data=body, method=method, headers=headers)
    try:
        with urllib.request.urlopen(req, timeout=120) as r:
            out = r.read()
            return out if raw else json.loads(out or b"{}")
    except urllib.error.HTTPError as e:
        if e.code == 404 and method == "GET" and not raw:
            return None
        sys.exit(f"AMO said {e.code} to {method} {url}: {e.read()[:600].decode(errors='replace')}")


def wait(what, url, done, every=5, limit=1800):
    start = time.time()
    while True:
        r = call("GET", url)
        if done(r):
            return r
        if time.time() - start > limit:
            sys.exit(f"AMO hasn't finished {what} after {limit // 60} minutes; run this again later")
        time.sleep(every)


def sign(xpi):
    addon, version = us.manifest(xpi)
    if not addon or not version:
        sys.exit(f"{xpi}: no add-on ID (browser_specific_settings.gecko.id) or version in manifest.json")
    have = os.path.join(STORE, f"{addon}.xpi")
    content = us.content(xpi)
    if os.path.isfile(have) and us.is_signed(have) and us.content(have) == content:
        print(f"{addon} {version}: already signed")
        return
    print(f"{addon} {version}: sending to addons.mozilla.org (unlisted)")
    up = call("POST", "/addons/upload/", form={"upload": (os.path.basename(xpi), open(xpi, "rb").read()), "channel": "unlisted"})
    up = wait("checking it", f"/addons/upload/{up['uuid']}/", lambda r: r and r.get("processed"))
    if not up.get("valid"):
        msgs = [m.get("message", "") for m in (up.get("validation") or {}).get("messages", []) if m.get("type") == "error"]
        sys.exit(f"{addon}: AMO's checks failed: " + "; ".join(msgs[:8]))
    if call("GET", f"/addons/addon/{addon}/") is None:
        call("POST", "/addons/addon/", data={"version": {"upload": up["uuid"]}})
    else:
        call("POST", f"/addons/addon/{addon}/versions/", data={"upload": up["uuid"]})
    v = wait("signing it", f"/addons/addon/{addon}/versions/{version}/",
             lambda r: r and (r.get("file") or {}).get("status") in ("public", "disabled"))
    if v["file"]["status"] != "public":
        sys.exit(f"{addon} {version}: AMO didn't sign it (status {v['file']['status']})")
    signed = call("GET", v["file"]["url"], raw=True)
    with tempfile.NamedTemporaryFile(suffix=".xpi", delete=False) as t:
        t.write(signed)
    if not us.is_signed(t.name) or us.content(t.name) != content:
        os.unlink(t.name)
        sys.exit(f"{addon}: the signed file from AMO isn't this add-on with a signature; not kept")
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
