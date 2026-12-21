#!/usr/bin/env python3
"""Makes Zirah's lists of the roots Windows trusts for signed programs and for
their timestamps, from the list Windows itself downloads (authroot.stl).

Windows apps (src/windows, src/common/peinfo.cpp) check a program's signature
against these instead of the web's roots: a website's root says nothing about who
made a program, and the roots that only sign programs (Microsoft's own, Sectigo's
and others' code-signing roots) aren't in the web's list at all.

How it is trusted, as Windows does it:
  1. Microsoft's two root certificates, over HTTPS from www.microsoft.com
  2. the list, over plain HTTP from ctldl.windowsupdate.com (Microsoft serves it
     only so), kept only if it carries Microsoft's signature, by those roots
  3. each root it names, from the same server, kept only if its SHA-1 (and the
     SHA-256 the list also gives) is the one the signed list names
A root is left out when the list takes code signing away from it, from any date.

Run by scripts/code-signing-roots.sh (in the build VM, which has OpenSSL 3).
  code-signing-roots.py OUTDIR
writes OUTDIR/code-signing-roots.pem and OUTDIR/timestamping-roots.pem.
"""
import datetime
import hashlib
import os
import struct
import subprocess
import sys
import tempfile
import time
import urllib.request
import zlib

LIST_URL = "http://ctldl.windowsupdate.com/msdownload/update/v3/static/trustedr/en/authrootstl.cab"
CERT_URL = "http://ctldl.windowsupdate.com/msdownload/update/v3/static/trustedr/en/{}.crt"
MS_ROOTS = [
    "https://www.microsoft.com/pki/certs/MicRooCerAut2011_2011_03_22.crt",
    "https://www.microsoft.com/pki/certs/MicRooCerAut_2010-06-23.crt",
]
CODE_SIGNING = "1.3.6.1.5.5.7.3.3"
TIME_STAMPING = "1.3.6.1.5.5.7.3.8"
# Windows' certificate properties in the list (wincrypt.h CERT_*_PROP_ID)
PROP = "1.3.6.1.4.1.311.10.11."
ENHKEY_USAGE = PROP + "9"
SHA256_HASH = PROP + "98"
DISALLOWED_FILETIME = PROP + "104"
DISALLOWED_ENHKEY_USAGE = PROP + "122"
NOT_BEFORE_FILETIME = PROP + "126"
NOT_BEFORE_ENHKEY_USAGE = PROP + "127"
CTL_TYPE = "1.3.6.1.4.1.311.10.1"


def fetch(url):
    req = urllib.request.Request(url, headers={"User-Agent": "ferrix-build"})
    for attempt in range(4):
        try:
            with urllib.request.urlopen(req, timeout=60) as r:
                return r.read()
        except OSError:
            if attempt == 3:
                raise
            time.sleep(2 + attempt * 3)


# ---- The cabinet (MS-CAB, MSZIP or stored) ------------------------------------------------

def unpack_cab(data):
    """The files in a one-cabinet .cab: name -> bytes."""
    if data[:4] != b"MSCF":
        raise SystemExit("the list isn't a cabinet")
    (coff_files,) = struct.unpack_from("<I", data, 16)
    folders, files, flags = struct.unpack_from("<HHH", data, 26)
    if flags & 3:
        raise SystemExit("the list spans cabinets")
    at = 36
    folder_res = data_res = 0
    if flags & 4:
        header_res, folder_res, data_res = struct.unpack_from("<HBB", data, at)
        at += 4 + header_res
    unpacked = []
    for _ in range(folders):
        start, blocks, kind = struct.unpack_from("<IHH", data, at)
        at += 8 + folder_res
        out, prev, b = bytearray(), b"", start
        for _ in range(blocks):
            _, size, _ = struct.unpack_from("<IHH", data, b)
            payload = data[b + 8 + data_res: b + 8 + data_res + size]
            b += 8 + data_res + size
            if kind & 0xF == 0:
                chunk = payload
            elif kind & 0xF == 1:
                if payload[:2] != b"CK":
                    raise SystemExit("a damaged block in the list")
                d = zlib.decompressobj(-15, zdict=prev) if prev else zlib.decompressobj(-15)
                chunk = d.decompress(payload[2:]) + d.flush()
            else:
                raise SystemExit("the list is packed in a way this script can't unpack")
            prev = bytes(chunk[-32768:])
            out += chunk
        unpacked.append(bytes(out))
    result, at = {}, coff_files
    for _ in range(files):
        size, offset, folder = struct.unpack_from("<IIH", data, at)
        end = data.index(b"\0", at + 16)
        name = data[at + 16:end].decode("latin-1")
        result[name] = unpacked[folder][offset:offset + size]
        at = end + 1
    return result


# ---- DER ----------------------------------------------------------------------------------

def tlv(b, i):
    tag = b[i]
    n = b[i + 1]
    i += 2
    if n & 0x80:
        k = n & 0x7F
        n = int.from_bytes(b[i:i + k], "big")
        i += k
    return tag, i, i + n


def items(b, start, end):
    i = start
    while i < end:
        tag, s, e = tlv(b, i)
        yield tag, s, e
        i = e


def oid(b):
    parts, v = [], 0
    for c in b:
        v = (v << 7) | (c & 0x7F)
        if not c & 0x80:
            parts.append(v)
            v = 0
    first = 0 if parts[0] < 40 else 1 if parts[0] < 80 else 2
    return ".".join(str(x) for x in [first, parts[0] - first * 40] + parts[1:])


def oids_in(b):
    """A DER SEQUENCE OF OBJECT IDENTIFIER (an EKU property's value)."""
    tag, s, e = tlv(b, 0)
    return [oid(b[vs:ve]) for t, vs, ve in items(b, s, e) if t == 0x06]


def list_bytes(stl):
    """The signed list: its whole DER and its contents octets."""
    _, s, e = tlv(stl, 0)
    kids = list(items(stl, s, e))
    _, s, e = tlv(stl, kids[1][1])
    signed = list(items(stl, s, e))
    content_info = next(k for k in signed if k[0] == 0x30 and stl[k[1]] == 0x06)
    ci = list(items(stl, content_info[1], content_info[2]))
    tag, s, e = tlv(stl, ci[1][1])
    at = ci[1][1] + (s - ci[1][1])
    if tag == 0x04:
        at = s
        tag, s, e = tlv(stl, s)
    return stl[at:e], stl[s:e]


def read_list(stl):
    """The signed list's date, number and roots: [(sha1 hex, {property oid: [values]})]."""
    _, s, e = tlv(stl, 0)                           # ContentInfo
    kids = list(items(stl, s, e))
    _, s, e = tlv(stl, kids[1][1])                  # [0] → SignedData
    signed = list(items(stl, s, e))
    content_info = next(k for k in signed if k[0] == 0x30 and stl[k[1]] == 0x06)
    ci = list(items(stl, content_info[1], content_info[2]))
    if oid(stl[ci[0][1]:ci[0][2]]) != CTL_TYPE:
        raise SystemExit("the signed content isn't a certificate trust list")
    tag, s, e = tlv(stl, ci[1][1])                  # [0] EXPLICIT → the list (or an OCTET STRING of it)
    if tag == 0x04:
        tag, s, e = tlv(stl, s)
    when, number, seen_usage, seen_alg, roots = None, None, False, False, []
    for tag, vs, ve in items(stl, s, e):
        if tag == 0x30 and not seen_usage:
            seen_usage = True
        elif tag == 0x02 and seen_usage and when is None:
            number = int.from_bytes(stl[vs:ve], "big")
        elif tag in (0x17, 0x18) and when is None:
            when = stl[vs:ve].decode()
        elif tag == 0x30 and when is not None and not seen_alg:
            seen_alg = True
        elif tag == 0x30 and seen_alg:
            for _, ts, te in items(stl, vs, ve):     # TrustedSubject
                parts = list(items(stl, ts, te))
                sha1 = stl[parts[0][1]:parts[0][2]].hex().upper()
                props = {}
                if len(parts) > 1:
                    for _, as_, ae in items(stl, parts[1][1], parts[1][2]):
                        a = list(items(stl, as_, ae))
                        key = oid(stl[a[0][1]:a[0][2]])
                        props[key] = [stl[x[1]:x[2]] for x in items(stl, a[1][1], a[1][2]) if x[0] == 0x04]
                roots.append((sha1, props))
    if when is None or not roots:
        raise SystemExit("the list has no roots in it")
    return when, number, roots


def openssl(*args, data=None):
    r = subprocess.run(["openssl", *args], input=data, capture_output=True)
    if r.returncode != 0:
        raise SystemExit("openssl " + " ".join(args[:2]) + ": " + r.stderr.decode(errors="replace").strip()[-400:])
    return r.stdout


def main():
    if len(sys.argv) != 2:
        raise SystemExit("usage: code-signing-roots.py OUTDIR")
    outdir = sys.argv[1]
    with tempfile.TemporaryDirectory() as tmp:
        # 1. Microsoft's roots, over HTTPS
        anchors = os.path.join(tmp, "microsoft-roots.pem")
        with open(anchors, "wb") as f:
            for url in MS_ROOTS:
                f.write(openssl("x509", "-inform", "DER", "-outform", "PEM", data=fetch(url)))
        # 2. The list, kept only with Microsoft's signature
        cab = unpack_cab(fetch(LIST_URL))
        stl = cab.get("authroot.stl")
        if not stl:
            raise SystemExit("the cabinet has no authroot.stl")
        stl_path = os.path.join(tmp, "authroot.stl")
        with open(stl_path, "wb") as f:
            f.write(stl)
        # (PKCS #7 with the list itself as content, which OpenSSL's cms can't read: smime
        # checks it given the signed bytes, by RFC 2315 the list's contents octets)
        whole, inner = list_bytes(stl)
        checked = False
        for content in (inner, whole):
            with open(os.path.join(tmp, "content"), "wb") as f:
                f.write(content)
            r = subprocess.run(["openssl", "smime", "-verify", "-inform", "DER", "-in", stl_path, "-binary",
                                "-content", os.path.join(tmp, "content"), "-CAfile", anchors, "-purpose", "any",
                                "-out", os.devnull], capture_output=True)
            if r.returncode == 0:
                checked = True
                break
        if not checked:
            raise SystemExit("the list doesn't carry Microsoft's signature: " + r.stderr.decode(errors="replace").strip()[-400:])
        when, number, roots = read_list(stl)
        stamp = when.rstrip("Z")
        when = datetime.datetime.strptime(stamp, "%y%m%d%H%M%S" if len(stamp) == 12 else "%Y%m%d%H%M%S").strftime("%Y-%m-%d")
        print(f"Windows' root list of {when} (number {number}): {len(roots)} roots, Microsoft's signature checks out")

        # 3. The roots Windows trusts for signing programs and for timestamps
        wanted = {CODE_SIGNING: [], TIME_STAMPING: []}
        left_out = 0
        for sha1, props in roots:
            if DISALLOWED_FILETIME in props:
                left_out += 1
                continue
            # No usages named: Windows trusts it for all of them (Microsoft's own roots)
            usage = set(oids_in(props[ENHKEY_USAGE][0])) if props.get(ENHKEY_USAGE) else {CODE_SIGNING, TIME_STAMPING}
            taken = set()
            for v in props.get(DISALLOWED_ENHKEY_USAGE, []):
                taken |= set(oids_in(v))
            if NOT_BEFORE_FILETIME in props:
                limited = props.get(NOT_BEFORE_ENHKEY_USAGE)
                taken |= set(oids_in(limited[0])) if limited else usage
            for use in wanted:
                if use in usage and use not in taken:
                    wanted[use].append((sha1, props))
        needed = {sha1: props for use in wanted for sha1, props in wanted[use]}
        print(f"{len(wanted[CODE_SIGNING])} for programs, {len(wanted[TIME_STAMPING])} for timestamps "
              f"({len(needed)} certificates to fetch; {left_out} switched off by Windows left out)")

        pems = {}
        for sha1, props in sorted(needed.items()):
            der = fetch(CERT_URL.format(sha1))
            if der.startswith(b"-----BEGIN"):
                der = openssl("x509", "-outform", "DER", data=der)
            if hashlib.sha1(der).hexdigest().upper() != sha1:
                raise SystemExit(f"{sha1}: what came isn't the root the list names")
            for v in props.get(SHA256_HASH, []):
                if len(v) == 32 and hashlib.sha256(der).digest() != v:
                    raise SystemExit(f"{sha1}: its SHA-256 isn't the one the list names")
            subject = openssl("x509", "-inform", "DER", "-noout", "-subject", "-nameopt", "oneline,-esc_msb,utf8",
                              data=der).decode().strip().removeprefix("subject=").strip()
            until = openssl("x509", "-inform", "DER", "-noout", "-enddate", data=der).decode().strip().split("=", 1)[1]
            pem = openssl("x509", "-inform", "DER", "-outform", "PEM", data=der).decode()
            pems[sha1] = (subject, hashlib.sha256(der).hexdigest().upper(), until, pem)

        made = datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%d")
        for use, name, what in ((CODE_SIGNING, "code-signing-roots.pem", "signed programs"),
                                (TIME_STAMPING, "timestamping-roots.pem", "the timestamps on signed programs")):
            chosen = sorted(wanted[use], key=lambda r: pems[r[0]][0].lower())
            path = os.path.join(outdir, name)
            with open(path + ".new", "w") as f:
                f.write(f"# The roots Windows trusts for {what}: {len(chosen)} of them.\n"
                        f"# From Windows' own root list of {when} (number {number}), checked against\n"
                        f"# Microsoft's signature; made {made} by scripts/code-signing-roots.sh.\n"
                        f"# Zirah's Windows apps read it (src/common/peinfo.cpp); nothing else does.\n\n")
                for sha1, _ in chosen:
                    subject, sha256, until, pem = pems[sha1]
                    f.write(f"# {subject}\n# SHA-256 {sha256}\n# until {until}\n{pem}\n")
            os.replace(path + ".new", path)
            print(f"wrote {path}")


if __name__ == "__main__":
    main()
