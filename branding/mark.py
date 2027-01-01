#!/usr/bin/env python3
"""Zirah's logo (0.9.7, chosen 22 Dec 2026 as "E with F", then made in steel
and gold the same day: "Build 2, steel and gold"): a zirah is mail armour,
and the logo is its round steel shield, the helmet standing in front of it
for the full crest. Steel worked with gold, as on Persian and Mughal arms: a
raised rim with gilt rivets, a gold line inside it, a blue field that glows
from the middle, a star of faceted steel rays, gilt bosses on steel collars;
the helmet has a fluted dome, a gold brow band and brass rings at the hem of
its mail. Writes the SVG files the image, the apps and the website use, drawn
only with what Qt's SVG renderer, rsvg-convert and browsers all draw alike
(paths, circles, ellipses, gradients, one mask; no filters or patterns).
Drawn from the general form of a round shield and a mail-curtained helmet; no
photo traced. The face on the real shield's centre boss is left out on purpose.

    branding/mark.py [OUT_DIR]       (default: branding/)

Every mark is drawn in a 100-unit box. Writes:
  zirah-mark-metal.svg   E, the round shield, as chosen: the everyday mark from
                         40 px up (app icons, About, the installer)
  zirah-mark-small.svg   E made for 16-39 px (the top bar draws the same in
                         src/shell/LauncherMark.qml, the browser tab, small
                         lists), redrawn for 0.9.14 ("3 Bigger bold E", 1 Jan
                         2027: the 0.9.7 one lost its gold and sank into dark
                         bars): fewer, thicker parts: a dark keyline outside a
                         light steel rim (one edge holds on light bars, the
                         other on dark ones), a dark line, a brighter field,
                         four wide white rays, and E's four gilt bosses back
                         as studs round a big gilt boss; no rivets, no gold line
  zirah-mark-flat.svg    E in two flat colours, ink and accent (the diagonal
                         rays shorter, as on 0.9.7's small E)
  zirah-crest.svg        F, the crest: E with the helmet in front (the sign-in,
                         start-up, log-out, the website, USB Maker); 60 px and up
  zirah-crest-under.svg  F's rim, dark ring, gold line and blue field only, and
  zirah-crest-over.svg   all the rest (the rays and the helmet; the crest has
                         no bosses, the helmet stands where they are): the shine
                         (labradorite: the blue flashes teal and green) is
                         drawn between the two (src/ui/CrestMark.qml,
                         branding/shine.py for the start-up screen)
"""
import math
import os
import sys

C = 50.0
BOSSES = ((35.2, 35.2), (64.8, 35.2), (35.2, 64.8), (64.8, 64.8))
FIELD_R = 37.5            # E's blue field (the shine fills this circle)
# The small E (LauncherMark.qml draws the same numbers): the keyline, the light
# rim, the dark line and the field; four rays; the studs (E's bosses, 21.9 from
# the middle, a little out from E's 20.9) and the boss
S_KEY, S_RIM, S_LINE, S_FIELD = 50, 46, 38.5, 36.5
S_RAY, S_RAY_HALF = 33, 8
S_STUD_AT, S_STUD, S_BOSS = 15.5, 7.2, 12.5
LIGHT = (-0.6, -0.8)      # towards the light: up, a little to the left


def rot(pts, deg):
    a = math.radians(deg)
    ca, sa = math.cos(a), math.sin(a)
    return [(C + (x - C) * ca - (y - C) * sa, C + (x - C) * sa + (y - C) * ca) for x, y in pts]


def poly(pts):
    return "M" + " L".join(f"{x:.2f} {y:.2f}" for x, y in pts) + " Z"


def ray(tip_r, base_r, half, deg):
    """A ray pointing up from the middle (its tip tip_r from the centre), turned by deg."""
    return poly(rot([(C, C - tip_r), (C + half, C - base_r), (C - half, C - base_r)], deg))


def mix(a, b, t):
    a, b = (tuple(int(c[i:i + 2], 16) for i in (1, 3, 5)) for c in (a, b))
    return "#%02X%02X%02X" % tuple(round(x + (y - x) * t) for x, y in zip(a, b))


def facets(tip_r, base_r, half, deg, lo="#5E6A7C", floor=.22):
    """A ray cut in two facets along its spine, each lit by the way it faces."""
    a = math.radians(deg)
    out = ""
    for side in (-1, 1):
        pts = rot([(C, C - tip_r), (C + side * half, C - base_r), (C, C - base_r + 1.5)], deg)
        lit = .5 + .5 * (side * math.cos(a) * LIGHT[0] + side * math.sin(a) * LIGHT[1])
        out += f'<path d="{poly(pts)}" fill="{mix(lo, "#FFFFFF", floor + (1 - floor) * lit)}"/>'
    return out


def boss(x, y, r, p, collar=None):
    """A gilt dome with a glint, on a steel collar when collar is given."""
    s = ""
    if collar:
        s += f'<circle cx="{x}" cy="{y}" r="{collar}" fill="url(#{p}gun)" stroke="#1B2029" stroke-opacity=".7" stroke-width=".7"/>'
    s += f'<circle cx="{x}" cy="{y}" r="{r}" fill="url(#{p}gold)" stroke="#1B2029" stroke-opacity=".55" stroke-width=".5"/>'
    gx, gy = x - r * .34, y - r * .38
    s += (f'<ellipse cx="{gx:.2f}" cy="{gy:.2f}" rx="{r * .34:.2f}" ry="{r * .22:.2f}" fill="#FFFFFF" fill-opacity=".9" '
          f'transform="rotate(-35 {gx:.2f} {gy:.2f})"/>')
    return s


def defs(p=""):
    return (f'<linearGradient id="{p}st" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="#EEF2F6"/><stop offset=".45" stop-color="#A7B3C2"/><stop offset="1" stop-color="#5B6676"/></linearGradient>'
            f'<linearGradient id="{p}gun" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="#C9D2DE"/><stop offset=".35" stop-color="#7C8899"/><stop offset=".7" stop-color="#4A5361"/><stop offset="1" stop-color="#262C36"/></linearGradient>'
            f'<radialGradient id="{p}blu" cx=".46" cy=".44" r=".58"><stop offset="0" stop-color="#B9DBFF"/><stop offset=".2" stop-color="#5FA0FF"/><stop offset=".55" stop-color="#2563EB"/><stop offset=".85" stop-color="#1D3E9E"/><stop offset="1" stop-color="#11265F"/></radialGradient>'
            f'<linearGradient id="{p}bevel" x1=".15" y1=".1" x2=".85" y2=".9"><stop offset="0" stop-color="#FFFFFF" stop-opacity=".95"/><stop offset=".45" stop-color="#FFFFFF" stop-opacity="0"/><stop offset=".55" stop-color="#0B0F16" stop-opacity="0"/><stop offset="1" stop-color="#0B0F16" stop-opacity=".6"/></linearGradient>'
            f'<linearGradient id="{p}recess" x1=".15" y1=".1" x2=".85" y2=".9"><stop offset="0" stop-color="#0B0F16" stop-opacity=".7"/><stop offset=".5" stop-color="#0B0F16" stop-opacity="0"/><stop offset="1" stop-color="#FFFFFF" stop-opacity=".55"/></linearGradient>'
            f'<radialGradient id="{p}dome" cx=".36" cy=".3" r=".78"><stop offset="0" stop-color="#FFFFFF"/><stop offset=".3" stop-color="#D3DBE5"/><stop offset=".72" stop-color="#7A8698"/><stop offset="1" stop-color="#323A47"/></radialGradient>'
            f'<radialGradient id="{p}gold" cx=".36" cy=".3" r=".78"><stop offset="0" stop-color="#FFF7D6"/><stop offset=".28" stop-color="#F6D27A"/><stop offset=".7" stop-color="#B8862B"/><stop offset="1" stop-color="#5A3A0A"/></radialGradient>'
            f'<linearGradient id="{p}goldln" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="#FFF1B8"/><stop offset=".5" stop-color="#D9A441"/><stop offset="1" stop-color="#7C5212"/></linearGradient>')


# ---- E, as chosen ----
def e_under(p=""):
    """The raised steel rim with its gilt rivets, the dark ring, the gold line, the blue field."""
    s = (f'<circle cx="50" cy="50" r="48" fill="url(#{p}st)"/>'
         f'<circle cx="50" cy="50" r="47.1" fill="none" stroke="url(#{p}bevel)" stroke-width="1.6"/>')
    for k in range(16):
        a = math.radians(k * 22.5 + 11.25)
        s += (f'<circle cx="{50 + 44.5 * math.sin(a):.2f}" cy="{50 - 44.5 * math.cos(a):.2f}" r="1.15" '
              f'fill="url(#{p}gold)" stroke="#1B2029" stroke-opacity=".5" stroke-width=".3"/>')
    return s + (f'<circle cx="50" cy="50" r="41.3" fill="none" stroke="url(#{p}recess)" stroke-width="1"/>'
                f'<circle cx="50" cy="50" r="40.6" fill="url(#{p}gun)"/>'
                f'<circle cx="50" cy="50" r="39.1" fill="none" stroke="url(#{p}goldln)" stroke-width="1.2"/>'
                f'<circle cx="50" cy="50" r="{FIELD_R}" fill="url(#{p}blu)"/>'
                f'<circle cx="50" cy="50" r="{FIELD_R - .55}" fill="none" stroke="url(#{p}recess)" stroke-width="1.1" stroke-opacity=".8"/>')


def star(p=""):
    """16 faceted steel rays: 8 short under 8 long."""
    return ("".join(facets(27.5, 9, 2.7, a + 22.5) for a in range(0, 360, 45))
            + "".join(facets(35, 9, 4.1, a) for a in range(0, 360, 45)))


def e_over(p="", edge=("#1B2029", .55)):
    """The star, four gilt bosses, the centre boss on its riveted collar, the edge."""
    s = star(p)
    for x, y in BOSSES:
        s += boss(x, y, 4.6, p, collar=6.1)
    s += f'<circle cx="50" cy="50" r="12.4" fill="url(#{p}gun)" stroke="#1B2029" stroke-opacity=".75" stroke-width=".8"/>'
    for k in range(8):
        a = math.radians(k * 45 + 22.5)
        s += f'<circle cx="{50 + 10.7 * math.sin(a):.2f}" cy="{50 - 10.7 * math.cos(a):.2f}" r=".9" fill="url(#{p}gold)"/>'
    return s + boss(50, 50, 8.5, p) + edge_ring(edge)


def edge_ring(edge=("#1B2029", .55)):
    return f'<circle cx="50" cy="50" r="48" fill="none" stroke="{edge[0]}" stroke-opacity="{edge[1]}" stroke-width="1.2"/>'


# ---- E for small sizes ----
def small_defs(p=""):
    """The small E's own gradients (in its body, so mark.defs() + e_small() still draws it)."""
    return (f'<linearGradient id="{p}slst" gradientUnits="userSpaceOnUse" x1="12" y1="6" x2="80" y2="96"><stop offset="0" stop-color="#F8FAFC"/><stop offset=".5" stop-color="#D2D9E2"/><stop offset="1" stop-color="#A7B2C0"/></linearGradient>'
            f'<radialGradient id="{p}sblu" gradientUnits="userSpaceOnUse" cx="45" cy="42" r="40"><stop offset="0" stop-color="#9CCBFF"/><stop offset=".3" stop-color="#4F93FB"/><stop offset=".7" stop-color="#2563EB"/><stop offset="1" stop-color="#1C4AC0"/></radialGradient>'
            # a brighter gilt than E's (its dark end goes brown at 20 px), lit from the top left
            f'<radialGradient id="{p}sgold" cx=".35" cy=".31" r=".75"><stop offset="0" stop-color="#FFF9DC"/><stop offset=".3" stop-color="#FFD766"/><stop offset=".75" stop-color="#D9A030"/><stop offset="1" stop-color="#94621A"/></radialGradient>')


def small_rays(deg=0):
    """Four wide rays, each two facets along its spine: the lit one white, the other steel."""
    out = ""
    for k in range(4):
        a = math.radians(deg + 90 * k)
        c, sn = math.cos(a), math.sin(a)
        tip = (C + S_RAY * sn, C - S_RAY * c)
        left, right = (C - S_RAY_HALF * c, C - S_RAY_HALF * sn), (C + S_RAY_HALF * c, C + S_RAY_HALF * sn)
        out += f'<path d="{poly([tip, left, (C, C)])}" fill="#FFFFFF"/><path d="{poly([tip, (C, C), right])}" fill="#D9E2EE"/>'
    return out


def e_small(p=""):
    s = (f'<defs>{small_defs(p)}</defs>'
         f'<circle cx="50" cy="50" r="{S_KEY}" fill="#10141C" fill-opacity=".92"/>'
         f'<circle cx="50" cy="50" r="{S_RIM}" fill="url(#{p}slst)"/>'
         f'<circle cx="50" cy="50" r="{S_LINE}" fill="#0C1E52"/>'
         f'<circle cx="50" cy="50" r="{S_FIELD}" fill="url(#{p}sblu)"/>'
         f'{small_rays()}')
    for dx, dy in ((-1, -1), (1, -1), (-1, 1), (1, 1)):
        s += (f'<circle cx="{50 + dx * S_STUD_AT:g}" cy="{50 + dy * S_STUD_AT:g}" r="{S_STUD}" fill="url(#{p}sgold)" '
              f'stroke="#281A06" stroke-opacity=".75" stroke-width="1.8"/>')
    return s + f'<circle cx="50" cy="50" r="{S_BOSS}" fill="url(#{p}sgold)" stroke="#281A06" stroke-opacity=".75" stroke-width="2"/>'


# ---- E in two flat colours (src/ui/Mark.qml draws the same) ----
def e_flat(ink="#0F172A", accent="#2563EB"):
    rays = "".join(f'<path d="{ray(31 if k % 2 == 0 else 26.5, 0, 5.4, k * 45)}"/>' for k in range(8))
    return ('<defs><mask id="rays" maskUnits="userSpaceOnUse" x="0" y="0" width="100" height="100">'
            f'<rect width="100" height="100" fill="#fff"/><g fill="#000">{rays}<circle cx="50" cy="50" r="10"/></g></mask></defs>'
            f'<circle cx="50" cy="50" r="44" fill="none" stroke="{ink}" stroke-width="8"/>'
            f'<circle cx="50" cy="50" r="34" fill="{accent}" mask="url(#rays)"/>'
            f'<circle cx="50" cy="50" r="5.5" fill="{ink}"/>')


# ---- the helmet: spike, dome, brow band, eye openings, nasal bar, mail curtain ----
CURTAIN = "M25.5 55 H74.5 C76.5 67 77.5 77 80 88 C70 93.5 60 96 50 96 C40 96 30 93.5 20 88 C22.5 77 23.5 67 25.5 55 Z"


def mail_rings():
    """Butted mail: rings 7 apart in rows 3 apart, every other row half a ring over."""
    out = []
    for j in range(17, 34):
        y = j * 3.0
        for i in range(0, 13):
            x = i * 7.0 + (3.5 if j % 2 else 0)
            if 52 <= y <= 99 and 16 <= x <= 84:
                out.append(f'<circle cx="{x:g}" cy="{y:g}" r="2.7"/>')
    return "".join(out)


def bez(p0, p1, p2, p3, t):
    return tuple((1 - t) ** 3 * a + 3 * (1 - t) ** 2 * t * b + 3 * (1 - t) * t * t * c + t ** 3 * d
                 for a, b, c, d in zip(p0, p1, p2, p3))


def helmet(p=""):
    s = (f'<path d="M50 3.5 L52.3 15 H47.7 Z" fill="url(#{p}hdome)" stroke="#1B2029" stroke-width=".8"/>'
         f'<circle cx="50" cy="3.2" r="2.3" fill="url(#{p}gold)" stroke="#1B2029" stroke-width=".6"/>')
    # the mail curtain, shaded darker towards its hem and its sides
    s += (f'<path d="{CURTAIN}" fill="#232A35"/>'
          f'<g fill="none" stroke="#C6D0DC" stroke-width="1.05" mask="url(#{p}curtain)">{mail_rings()}</g>'
          f'<path d="{CURTAIN}" fill="url(#{p}mshade)"/><path d="{CURTAIN}" fill="url(#{p}mside)"/>'
          f'<path d="{CURTAIN}" fill="none" stroke="#1B2029" stroke-width="1.5"/>')
    # a fringe of brass rings along the hem
    for k in range(13):
        t = k / 12
        x, y = (bez((80, 88), (70, 93.5), (60, 96), (50, 96), t * 2) if t <= .5
                else bez((50, 96), (40, 96), (30, 93.5), (20, 88), t * 2 - 1))
        s += f'<circle cx="{x:.2f}" cy="{y + 1.2:.2f}" r="1.9" fill="none" stroke="#E2B04F" stroke-width="1.1"/>'
    # narrow eye openings under the brow
    s += (f'<path d="M31.5 56 H46 C45.6 60.4 43 62.6 38.8 62.6 C34.6 62.6 32 60.4 31.5 56 Z" fill="url(#{p}eye)"/>'
          f'<path d="M54 56 H68.5 C68 60.4 65.4 62.6 61.2 62.6 C57 62.6 54.4 60.4 54 56 Z" fill="url(#{p}eye)"/>')
    # the dome, fluted, with a sharp highlight, and the gilt collar under the spike
    s += (f'<path d="M50 15 C61 21 73 28 75 47 V52 H25 V47 C27 28 39 21 50 15 Z" fill="url(#{p}hdome)" stroke="#1B2029" stroke-width="1.5"/>'
          f'<path d="M50 16.5 C44 24 40 34 38.5 47.5 M50 16.5 C56 24 60 34 61.5 47.5" fill="none" stroke="#1B2029" stroke-opacity=".3" stroke-width=".9"/>'
          f'<path d="M48.6 17.5 C42.8 25 38.8 34.5 37.2 47.5" fill="none" stroke="#FFFFFF" stroke-opacity=".55" stroke-width=".7"/>'
          f'<path d="M43.5 21.5 C36.5 27.5 32.2 35.5 30.6 45" fill="none" stroke="#FFFFFF" stroke-opacity=".9" stroke-width="2.4" stroke-linecap="round"/>'
          f'<ellipse cx="50" cy="15.6" rx="4.4" ry="2.2" fill="url(#{p}gold)" stroke="#1B2029" stroke-width=".7"/>')
    # the gold brow band with four steel rivets
    s += (f'<rect x="22.5" y="47.5" width="55" height="8.5" rx="2.5" fill="url(#{p}goldln)" stroke="#1B2029" stroke-width="1.1"/>'
          f'<path d="M24.5 49.2 H75.5" stroke="#FFFFFF" stroke-opacity=".45" stroke-width=".8" stroke-linecap="round"/>')
    for x in (28, 36, 64, 72):
        s += f'<circle cx="{x}" cy="51.9" r="1.35" fill="url(#{p}dome)" stroke="#1B2029" stroke-opacity=".6" stroke-width=".4"/>'
    # the nasal bar, ending in a leaf, under a gilt lozenge
    s += (f'<path d="M48 31 H52 V67.5 C55.2 70 55.2 74.8 50 78.6 C44.8 74.8 44.8 70 48 67.5 Z" fill="url(#{p}st)" stroke="#1B2029" stroke-width=".9"/>'
          f'<path d="M49.2 33 V67" stroke="#FFFFFF" stroke-opacity=".6" stroke-width=".7"/>'
          f'<path d="M50 22 C54 26 54.5 31 50 35 C45.5 31 46 26 50 22 Z" fill="url(#{p}gold)" stroke="#1B2029" stroke-width=".7"/>')
    return s


def helmet_defs(p=""):
    return (f'<mask id="{p}curtain" maskUnits="userSpaceOnUse" x="0" y="0" width="100" height="100">'
            f'<path d="{CURTAIN}" fill="#fff"/></mask>'
            f'<linearGradient id="{p}hdome" x1="0" y1="0" x2="1" y2=".35"><stop offset="0" stop-color="#F5F8FB"/><stop offset=".3" stop-color="#CCD5E0"/><stop offset=".7" stop-color="#717D8F"/><stop offset="1" stop-color="#363E4B"/></linearGradient>'
            f'<linearGradient id="{p}eye" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#020306"/><stop offset="1" stop-color="#1C2533"/></linearGradient>'
            f'<linearGradient id="{p}mshade" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#05070B" stop-opacity=".05"/><stop offset=".55" stop-color="#05070B" stop-opacity=".12"/><stop offset="1" stop-color="#05070B" stop-opacity=".62"/></linearGradient>'
            f'<linearGradient id="{p}mside" x1="0" y1="0" x2="1" y2="0"><stop offset="0" stop-color="#05070B" stop-opacity=".45"/><stop offset=".3" stop-color="#05070B" stop-opacity="0"/><stop offset=".7" stop-color="#05070B" stop-opacity="0"/><stop offset="1" stop-color="#05070B" stop-opacity=".55"/></linearGradient>')


HELMET_AT = "translate(19 7) scale(.62)"     # the helmet in front of the shield


def crest_over(p=""):
    """The star (no bosses: the helmet stands where they are), the edge, the helmet."""
    return star(p) + edge_ring() + f'<g transform="{HELMET_AT}">{helmet(p)}</g>'


def svg(defs_, body):
    return ('<svg xmlns="http://www.w3.org/2000/svg" width="100" height="100" viewBox="0 0 100 100">'
            f'<defs>{defs_}</defs>{body}</svg>\n')


def files():
    d = defs()
    return {
        "zirah-mark-metal.svg": svg(d, e_under() + e_over()),
        "zirah-mark-small.svg": svg(d, e_small()),
        "zirah-mark-flat.svg": svg("", e_flat()).replace("<defs></defs>", ""),
        "zirah-crest.svg": svg(d + helmet_defs(), e_under() + crest_over()),
        "zirah-crest-under.svg": svg(d, e_under()),
        "zirah-crest-over.svg": svg(d + helmet_defs(), crest_over()),
    }


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.dirname(os.path.abspath(__file__))
    for name, text in files().items():
        with open(os.path.join(out, name), "w") as fh:
            fh.write(text)
        print(name, len(text), "bytes")


if __name__ == "__main__":
    main()
