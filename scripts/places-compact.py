#!/usr/bin/env python3
# Compacts GeoNames' cities5000 (every town of 5,000 people or more, about
# 50,000 of them; CC BY 4.0, https://www.geonames.org) and its admin1 names
# into Zirah's offline places list, /usr/share/zirah/places/places.bin,
# read by src/common/places.cpp (Weather's "Add a place", Clocks' world
# clocks). Run by scripts/build-places.sh; nothing here goes online.
#
#   places-compact.py cities5000.txt admin1CodesASCII.txt DATE OUT
#
# The file (little-endian):
#   header, 64 bytes: "FXPLACE1", u32 count, u32 tzCount, u32 admin1Count,
#     u32 records, u32 tz, u32 admin1, u32 strings, u32 stringsSize,
#     u32 date (YYYYMMDD of the GeoNames files), then zeros
#   records, 28 bytes each, the most people first: u32 geonameid,
#     i32 latitude and i32 longitude (in 1e-5 degrees), u32 population,
#     i16 height in metres (-32768: not known), u16 time zone (its top bit:
#     the country's capital), u16 admin1 (0xFFFF: none), 2 bytes country
#     code, u32 offset of the name in the strings
#   time zones and admin1 names: u32 each, offsets into the strings
#   strings: UTF-8, each ending in a zero. After a record's name come its
#     search keys, its other names folded (lower case, accents gone), one
#     after another, ending in an empty one. The name's own folded form is
#     among them only when the name isn't plain ASCII (an ASCII name is
#     matched by itself, case aside).
import struct
import sys
import unicodedata



def fold(s):
    s = unicodedata.normalize('NFKD', s)
    s = ''.join(c for c in s if not unicodedata.combining(c))
    return s.casefold().strip()


def good_alt(a):
    if not a or len(a) > 40 or 'http' in a:
        return False
    if any(c.isdigit() for c in a):
        return False
    if a.isupper() and len(a) <= 5:      # airport and station codes
        return False
    return True


def latin(s):
    return all(ord(c) < 0x250 or not c.isalpha() for c in s)


def main():
    cities, admin1file, date, out = sys.argv[1:5]
    admin1 = {}
    with open(admin1file, encoding='utf-8') as f:
        for line in f:
            p = line.rstrip('\n').split('\t')
            if len(p) >= 2:
                admin1[p[0]] = p[1]

    rows = []
    with open(cities, encoding='utf-8') as f:
        for line in f:
            p = line.rstrip('\n').split('\t')
            if len(p) < 19:
                continue
            gid = int(p[0])
            name, ascii_name = p[1], p[2]
            alts = [a for a in p[3].split(',') if a]
            lat, lon = float(p[4]), float(p[5])
            fcode, cc = p[7], p[8]
            a1 = p[10]
            pop = int(p[14] or 0)
            elev = p[15].strip()
            dem = p[16].strip()
            h = None
            if elev and elev.lstrip('-').isdigit():
                h = int(elev)
            elif dem and dem.lstrip('-').isdigit() and int(dem) > -9999:
                h = int(dem)
            tz = p[17]
            if not tz or len(cc) != 2:
                continue
            rows.append((gid, name, ascii_name, alts, lat, lon, fcode, cc, a1, pop, h, tz))

    rows.sort(key=lambda r: (-r[9], r[0]))

    strings = bytearray()
    pool = {}

    def put(s):
        if s in pool:
            return pool[s]
        off = len(strings)
        strings.extend(s.encode('utf-8') + b'\0')
        pool[s] = off
        return off

    put('')
    tzs, tz_index = [], {}
    a1s, a1_index = [], {}
    recs = bytearray()
    for gid, name, ascii_name, alts, lat, lon, fcode, cc, a1, pop, h, tz in rows:
        if tz not in tz_index:
            tz_index[tz] = len(tzs)
            tzs.append(put(tz))
        a1key = cc + '.' + a1
        if a1key in admin1:
            if a1key not in a1_index:
                a1_index[a1key] = len(a1s)
                a1s.append(put(admin1[a1key]))
            ai = a1_index[a1key]
        else:
            ai = 0xFFFF
        keys = []
        skip = [name.lower()] if name.isascii() else []
        for k in (fold(name), fold(ascii_name)):
            if k and k not in keys and k not in skip:
                keys.append(k)
        # Other names (Lisboa, München, 東京, Москва): all of them for cities of a
        # million or more; for other bigger towns only some, the
        # shortest first (usually the everyday ones), some in Latin letters
        # and some in other scripts
        caps = [(1000000, 400, 400), (100000, 12, 8), (15000, 0, 2)]
        lat_cap = oth_cap = 0
        for at_least, lc, oc in caps:
            if pop >= at_least:
                lat_cap, oth_cap = lc, oc
                break
        if lat_cap or oth_cap:
            seen = set(keys) | set(skip)
            lat_alts, oth_alts = [], []
            for a in alts:
                if not good_alt(a):
                    continue
                k = fold(a)
                if not k or k in seen:
                    continue
                seen.add(k)
                (lat_alts if latin(a) else oth_alts).append(k)
            lat_alts.sort(key=len)
            oth_alts.sort(key=len)
            keys += lat_alts[:lat_cap] + oth_alts[:oth_cap]
        noff = len(strings)
        strings.extend(name.encode('utf-8') + b'\0' + b''.join(k.encode('utf-8') + b'\0' for k in keys) + b'\0')
        tzf = tz_index[tz] | (0x8000 if fcode == 'PPLC' else 0)
        recs.extend(struct.pack('<IiiIhHH2sI', gid, round(lat * 1e5), round(lon * 1e5), pop,
                                h if h is not None and -32767 <= h <= 32767 else -32768,
                                tzf, ai, cc.encode('ascii'), noff))

    header_size = 64
    off_records = header_size
    off_tz = off_records + len(recs)
    off_a1 = off_tz + 4 * len(tzs)
    off_strings = off_a1 + 4 * len(a1s)
    header = b'FXPLACE1' + struct.pack('<9I', len(rows), len(tzs), len(a1s), off_records, off_tz, off_a1,
                                       off_strings, len(strings), int(date))
    header += b'\0' * (header_size - len(header))
    with open(out, 'wb') as f:
        f.write(header)
        f.write(recs)
        f.write(struct.pack('<%dI' % len(tzs), *tzs))
        f.write(struct.pack('<%dI' % len(a1s), *a1s))
        f.write(strings)
    print('%d places, %d time zones, %d regions, %d bytes' % (len(rows), len(tzs), len(a1s),
                                                             header_size + len(recs) + 4 * (len(tzs) + len(a1s)) + len(strings)))


if __name__ == '__main__':
    main()
