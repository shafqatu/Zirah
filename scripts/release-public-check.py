#!/usr/bin/env python3
"""A release as anyone gets it, without a login (scripts/release.sh's last
step; docs/design.md, "One command for a release"): every file each folder's
SHA256SUMS names answers at its address with the right size, the lists,
signatures, descriptions and other small files are byte for byte ours, and
pieces from the start, middle and end of each big file match ours.

    release-public-check.py [--only-version V] NAME URL DIR [NAME URL DIR]...

URL: where DIR's files are served, ending in /: the release page as
https://github.com/OWNER/REPO/releases/latest/download/, a channel as
…/releases/download/ARCH-CHANNEL/. --only-version V: in folders that keep
earlier versions (update channels), only the files of V and the files
that aren't any version's add-on (the rest was checked when it came).
Exit 1 when anything is wrong."""
import concurrent.futures as cf, os, random, re, sys, urllib.request as u

SMALL = 3_000_000


def get(url, rng=None, head=False):
    q = u.Request(url, method='HEAD' if head else 'GET',
                  headers={'User-Agent': 'zirah-release-check', **({'Range': 'bytes=%d-%d' % rng} if rng else {})})
    err = None
    for _ in range(4):
        try:
            with u.urlopen(q, timeout=60) as r:
                return r.status, int(r.headers.get('Content-Length', -1)), b'' if head else r.read()
        except Exception as e:
            err = e
    return 0, -1, str(err).encode()


def check(job):
    base, d, f = job
    p = os.path.join(d, f)
    n = os.path.getsize(p)
    if n < SMALL:
        s, l, b = get(base + f)
        return f, s == 200 and b == open(p, 'rb').read(), s, n
    s, l, _ = get(base + f, head=True)
    ok = s == 200 and l == n
    if ok:
        with open(p, 'rb') as h:
            for at in (0, random.randrange(n - 65536), n - 65536):
                h.seek(at)
                ok = ok and get(base + f, (at, at + 65535))[2] == h.read(65536)
    return f, ok, s, n


GITHUB_MAX = 2147483647   # as in release-github.sh: GitHub's largest release file


def main():
    a = sys.argv[1:]
    only = None
    if a[:1] == ['--only-version']:
        only, a = a[1], a[2:]
    if not a or len(a) % 3:
        print(__doc__); sys.exit(2)
    bad = 0
    for i in range(0, len(a), 3):
        name, base, d = a[i:i + 3]
        files = [l.split()[1].lstrip('*') for l in open(os.path.join(d, 'SHA256SUMS')) if l.strip()]
        if only and os.path.exists(os.path.join(d, '.line')):
            # an update channel: this version's files, and every file that isn't an add-on's
            files = [f for f in files if ('_%s.' % only) in f or not f.startswith('addon-')]
        files += ['SHA256SUMS', 'SHA256SUMS.gpg', 'SHA256SUMS.mldsa']
        files = [f for f in files if os.path.exists(os.path.join(d, f))]
        if '://github.com/' in base:
            # GitHub takes no file of 2 GiB or more: such an .iso is on the
            # mirror only, and publish.sh mirror-check looks at it there
            big = [f for f in files if os.path.getsize(os.path.join(d, f)) > GITHUB_MAX]
            for f in big:
                print('%s: %s is 2 GiB or more: on the mirror only, not looked for here' % (name, f))
            files = [f for f in files if f not in big]
        with cf.ThreadPoolExecutor(12) as ex:
            res = list(ex.map(check, [(base, d, f) for f in files]))
        wrong = [r for r in res if not r[1]]
        bad += len(wrong)
        print('%s: %d of %d files right (%s)' % (name, len(res) - len(wrong), len(res), base))
        for r in wrong[:10]:
            print('  WRONG %s (answer %s, ours %d bytes)' % (r[0], r[2], r[3]))
    sys.exit(1 if bad else 0)


if __name__ == '__main__':
    main()
