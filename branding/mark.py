#!/usr/bin/env python3
"""Zirah's logo (0.9.7, chosen 22 Dec 2026 as "E with F"): a zirah is mail
armour, and the logo is its round steel shield, the helmet standing in front
of it for the full crest. Writes the SVG files the image, the apps and the
website use, drawn only with what Qt's SVG renderer, rsvg-convert and browsers
all draw alike (paths, circles, gradients, one mask; no filters or patterns).
Drawn from the general form of a round shield and a mail-curtained helmet; no
photo traced. The face on the real shield's centre boss is left out on purpose.

    branding/mark.py [OUT_DIR]       (default: branding/)

Every mark is drawn in a 100-unit box. Writes:
  zirah-mark-metal.svg   E, the round shield, as chosen: the everyday mark from
                         40 px up (app icons, About, the installer)
  zirah-mark-small.svg   E made for 16-39 px (the top bar draws the same in
                         src/shell/LauncherMark.qml, the browser tab, small
                         lists): no engraving and no bosses, a wider dark ring,
                         8 wide rays, a plain steel centre boss
  zirah-mark-flat.svg    E in two flat colours, ink and accent
  zirah-crest.svg        F, the crest: E with the helmet in front (the sign-in,
                         start-up, log-out, the website, USB Maker); 60 px and up
  zirah-crest-under.svg  F's steel rim, dark ring and blue field only, and
  zirah-crest-over.svg   all the rest (rays, bosses, helmet): the shine
                         (labradorite: the blue flashes teal and green) is
                         drawn between the two (src/ui/CrestMark.qml,
                         branding/shine.py for the start-up screen)
"""
import math
import os
import sys

C = 50.0
BOSSES = ((35.2, 35.2), (64.8, 35.2), (35.2, 64.8), (64.8, 64.8))
FIELD_R = 33.5            # E's blue field (the shine fills this circle)
# The small E's rings and rays (LauncherMark.qml draws the same numbers)
S_FIELD, S_RING, S_TIP, S_HALF, S_BOSS = 35, 40.5, 32, 5.6, 9.5


def rot(pts, deg):
    a = math.radians(deg)
    ca, sa = math.cos(a), math.sin(a)
    return [(C + (x - C) * ca - (y - C) * sa, C + (x - C) * sa + (y - C) * ca) for x, y in pts]


def poly(pts):
    return "M" + " L".join(f"{x:.2f} {y:.2f}" for x, y in pts) + " Z"


def ray(tip_r, base_r, half, deg):
    """A ray pointing up from the middle (its tip tip_r from the centre), turned by deg."""
    return poly(rot([(C, C - tip_r), (C + half, C - base_r), (C - half, C - base_r)], deg))


def defs(p=""):
    return (f'<linearGradient id="{p}st" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="#EEF2F6"/><stop offset=".45" stop-color="#A7B3C2"/><stop offset="1" stop-color="#5B6676"/></linearGradient>'
            f'<linearGradient id="{p}gun" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="#C9D2DE"/><stop offset=".35" stop-color="#7C8899"/><stop offset=".7" stop-color="#4A5361"/><stop offset="1" stop-color="#262C36"/></linearGradient>'
            f'<radialGradient id="{p}blu" cx=".38" cy=".32" r=".8"><stop offset="0" stop-color="#7DB4FF"/><stop offset=".55" stop-color="#2F6FE8"/><stop offset="1" stop-color="#173A9A"/></radialGradient>')


# ---- E, as chosen ----
def e_under(p=""):
    """The steel rim (with its engraved ring of dots), the dark ring, the blue field."""
    return (f'<circle cx="50" cy="50" r="48" fill="url(#{p}st)"/>'
            f'<circle cx="50" cy="50" r="43" fill="none" stroke="#5B6676" stroke-width="1.1" stroke-dasharray="1.2 2.4"/>'
            f'<circle cx="50" cy="50" r="36.5" fill="url(#{p}gun)"/>'
            f'<circle cx="50" cy="50" r="{FIELD_R}" fill="url(#{p}blu)"/>')


def e_over(p="", edge=("#1B2029", .6)):
    """16 steel rays (8 long, 8 short), four bosses, the centre boss, the edge."""
    rays = "".join(f'<path d="{ray(32.5, 10, 2.7, a)}"/>' for a in range(0, 360, 45))
    rays += "".join(f'<path d="{ray(27, 10, 1.8, a + 22.5)}"/>' for a in range(0, 360, 45))
    bosses = "".join(f'<circle cx="{x}" cy="{y}" r="5"/>' for x, y in BOSSES)
    glints = "".join(f'<circle cx="{x - 1.4:.1f}" cy="{y - 1.4:.1f}" r="1.5"/>' for x, y in BOSSES)
    return (f'<g fill="#E3E9F0">{rays}</g>'
            f'<g fill="url(#{p}gun)" stroke="#1B2029" stroke-width=".8">{bosses}</g>'
            f'<g fill="#FFFFFF" fill-opacity=".8">{glints}</g>'
            f'<circle cx="50" cy="50" r="10" fill="url(#{p}gun)" stroke="#1B2029" stroke-width="1"/>'
            f'<circle cx="50" cy="50" r="6.5" fill="url(#{p}st)"/>'
            f'<circle cx="47.6" cy="47.6" r="2" fill="#FFFFFF" fill-opacity=".85"/>'
            f'<circle cx="50" cy="50" r="48" fill="none" stroke="{edge[0]}" stroke-opacity="{edge[1]}" stroke-width="1.8"/>')


# ---- E for small sizes ----
def e_small(p=""):
    g = "".join(f'<path d="{ray(S_TIP, 0, S_HALF, k * 45)}"/>' for k in range(8))
    return (f'<circle cx="50" cy="50" r="48" fill="url(#{p}st)"/>'
            f'<circle cx="50" cy="50" r="{S_RING}" fill="url(#{p}gun)"/>'
            f'<circle cx="50" cy="50" r="{S_FIELD}" fill="url(#{p}blu)"/>'
            f'<g fill="#F4F7FB">{g}</g>'
            f'<circle cx="50" cy="50" r="{S_BOSS}" fill="url(#{p}st)" stroke="#1B2029" stroke-opacity=".55" stroke-width="1.6"/>'
            f'<circle cx="50" cy="50" r="46.7" fill="none" stroke="#1B2029" stroke-opacity=".6" stroke-width="2.8"/>')


# ---- E in two flat colours (src/ui/Mark.qml draws the same) ----
def e_flat(ink="#0F172A", accent="#2563EB"):
    rays = "".join(f'<path d="{ray(31, 0, 5.4, k * 45)}"/>' for k in range(8))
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


def helmet(p=""):
    return (f'<path d="M50 1 L52.6 15 H47.4 Z" fill="url(#{p}gun)"/>'
            f'<circle cx="50" cy="15" r="2.8" fill="url(#{p}gun)"/>'
            f'<path d="M50 15 C61 21 73 28 75 47 V52 H25 V47 C27 28 39 21 50 15 Z" fill="url(#{p}st)" stroke="#1B2029" stroke-width="1.6"/>'
            f'<path d="M42 23 C35 29 31.5 37 30.5 46" fill="none" stroke="#FFFFFF" stroke-opacity=".7" stroke-width="2.2" stroke-linecap="round"/>'
            f'<path d="{CURTAIN}" fill="#2B323E"/>'
            f'<g fill="none" stroke="#B9C4D2" stroke-width="1.1" mask="url(#{p}curtain)">{mail_rings()}</g>'
            f'<path d="{CURTAIN}" fill="none" stroke="#1B2029" stroke-width="1.6"/>'
            f'<path d="M31 56 H46 V60 C46 64 43.5 66.5 38.5 66.5 C33.5 66.5 31 64 31 60 Z" fill="#0B0E13"/>'
            f'<path d="M54 56 H69 V60 C69 64 66.5 66.5 61.5 66.5 C56.5 66.5 54 64 54 60 Z" fill="#0B0E13"/>'
            f'<rect x="22.5" y="47.5" width="55" height="8.5" rx="2.5" fill="url(#{p}gun)" stroke="#1B2029" stroke-width="1.2"/>'
            f'<path d="M50 22 C54 26 54.5 31 50 35 C45.5 31 46 26 50 22 Z" fill="url(#{p}gun)"/>'
            f'<path d="M47.6 33 H52.4 V79 L50 88 L47.6 79 Z" fill="url(#{p}st)" stroke="#1B2029" stroke-width="1"/>')


def helmet_defs(p=""):
    return (f'<mask id="{p}curtain" maskUnits="userSpaceOnUse" x="0" y="0" width="100" height="100">'
            f'<path d="{CURTAIN}" fill="#fff"/></mask>')


HELMET_AT = "translate(19 7) scale(.62)"     # the helmet in front of the shield


def crest_over(p=""):
    return e_over(p) + f'<g transform="{HELMET_AT}">{helmet(p)}</g>'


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
