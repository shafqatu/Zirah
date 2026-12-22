#!/usr/bin/env python3
"""The door-shield logo (21 Dec 2026): today's vault door set in a riveted
heater shield. Writes the SVG files the image, the apps and the website use,
drawn only with what Qt's SVG renderer, rsvg-convert and browsers all draw
alike (paths, circles, gradients and one mask; no filters or patterns), so
the rusted look's texture is baked in as shapes.

    branding/mark.py [OUT_DIR]       (default: branding/)

Writes:
  zirah-mark-metal.svg       shiny steel: the logo everywhere by default
  zirah-mark-rust.svg        rusted iron: the extra look people can choose
  zirah-mark-mail.svg        shiny steel with mail rings in the field (a draft)
  zirah-mark-flat.svg        one colour on the website (ink and accent)
  zirah-mark-flat-small.svg  the shield and the door only, in two flat colours
  zirah-mark-badge.svg       the steel badge, the logo made for small sizes: the
                             top bar's start button (src/shell/LauncherMark.qml
                             draws the same in QML) and the website's favicon
                             and top bar

A thin light edge goes round the outside and a soft shadow under it, so the
shield stands out on light backdrops (the shadow) and dark ones (the edge).
"""
import os
import random
import sys

OUT = "M50 5 L87 15.5 V46 C87 70.5 70.5 86.5 50 96 C29.5 86.5 13 70.5 13 46 V15.5 Z"
IN = "M50 12.5 L80 21 V46 C80 66 66.5 79.5 50 87.5 C33.5 79.5 20 66 20 46 V21 Z"
HIL = "M17.5 44 V19 L50 9.5"
CX, CY = 50, 48           # the door's centre
RIVETS = [(50, 31), (64.7, 39.5), (64.7, 56.5), (50, 65), (35.3, 56.5), (35.3, 39.5)]

FINISH = {
    "steel": dict(
        rim=[(0, "#E3E9F1"), (.22, "#8A96A7"), (.45, "#3A4352"), (.6, "#9AA6B6"), (.8, "#4A5361"), (1, "#1B2029")],
        face=[(0, "#1E3A8A"), (.38, "#7DB4FF"), (.6, "#2F6FE8"), (1, "#172E6E")],
        field=[(0, "#F1F5F9"), (.5, "#94A3B8"), (1, "#334155")],
        boss=[(0, "#FFFFFF"), (.35, "#B8C3D1"), (1, "#2E3542")],
        hi="#FFFFFF", hi_op=.85, shadow=.22),
    "rust": dict(
        rim=[(0, "#D68A4C"), (.25, "#8C3B17"), (.48, "#4A1D0B"), (.62, "#A9542A"), (.82, "#5B260F"), (1, "#2A1006")],
        face=[(0, "#1F3A5C"), (.4, "#4C7499"), (.65, "#2E557D"), (1, "#16293F")],
        field=[(0, "#E7A46A"), (.5, "#9A4A22"), (1, "#3B170A")],
        boss=[(0, "#F4C08E"), (.35, "#B0602F"), (1, "#3A1608")],
        hi="#FFD9B0", hi_op=.45, shadow=.28),
}


def stops(s):
    return "".join(f'<stop offset="{o}" stop-color="{c}"/>' for o, c in s)


def handle_mask():
    # The vault handle cut out of the door's face: three spokes with knobs and a hub
    t = "translate(50 48) scale(.62) translate(-50 -50)"
    return (f'<mask id="handle" maskUnits="userSpaceOnUse" x="0" y="0" width="100" height="100">'
            f'<rect width="100" height="100" fill="#fff"/><g transform="{t}">'
            '<path d="M50 45 L50 35 M54.33 52.5 L62.99 57.5 M45.67 52.5 L37.01 57.5" fill="none" stroke="#000" stroke-width="5" stroke-linecap="round"/>'
            '<circle cx="50" cy="33" r="4"/><circle cx="64.72" cy="58.5" r="4"/><circle cx="35.28" cy="58.5" r="4"/><circle cx="50" cy="50" r="4.5"/>'
            '</g></mask>')


def rust_texture(seed=7):
    """Blotches, pits and grain over the metal, kept inside the shield."""
    r = random.Random(seed)
    s = []
    for _ in range(46):                                   # orange blooms
        x, y = r.uniform(13, 87), r.uniform(5, 96)
        s.append(f'<ellipse cx="{x:.1f}" cy="{y:.1f}" rx="{r.uniform(1.5, 5.5):.1f}" ry="{r.uniform(1, 4):.1f}" '
                 f'transform="rotate({r.randint(0, 179)} {x:.1f} {y:.1f})" fill="{r.choice(["#A8491A", "#C2652C", "#8E3A15"])}" fill-opacity="{r.uniform(.25, .55):.2f}"/>')
    for _ in range(70):                                   # dark pits
        s.append(f'<circle cx="{r.uniform(13, 87):.1f}" cy="{r.uniform(5, 96):.1f}" r="{r.uniform(.25, .8):.2f}" fill="#2A0F05" fill-opacity="{r.uniform(.4, .8):.2f}"/>')
    for _ in range(160):                                  # grain
        s.append(f'<circle cx="{r.uniform(13, 87):.1f}" cy="{r.uniform(5, 96):.1f}" r=".3" fill="{r.choice(["#5C220A", "#E09A5E"])}" fill-opacity=".5"/>')
    return f'<g mask="url(#shield)">{"".join(s)}</g>'


def mail_rings():
    """Butted mail in the field between the rim and the door (a zirah's rings)."""
    s = []
    row = 0
    y = 12.0
    while y < 90:
        x = 18.0 + (2.0 if row % 2 else 0)
        while x < 84:
            if (x - CX) ** 2 + (y - CY) ** 2 > 21.5 ** 2:
                light = "#E2E8F0" if row % 2 == 0 else "#AEB9C7"
                s.append(f'<circle cx="{x:.1f}" cy="{y:.1f}" r="1.75" fill="none" stroke="{light}" stroke-width=".55"/>')
                s.append(f'<path d="M{x - 1.6:.1f} {y + .5:.1f} A1.75 1.75 0 0 0 {x + 1.6:.1f} {y + .5:.1f}" fill="none" stroke="#334155" stroke-opacity=".7" stroke-width=".45"/>')
            x += 4.0
        y += 2.6
        row += 1
    return f'<g mask="url(#fieldMask)">{"".join(s)}</g>'


def metal(finish, mail=False):
    f = FINISH[finish]
    defs = (f'<linearGradient id="rim" x1="0" y1="0" x2="1" y2="1">{stops(f["rim"])}</linearGradient>'
            f'<linearGradient id="face" x1="1" y1="0" x2="0" y2="1">{stops(f["face"])}</linearGradient>'
            f'<linearGradient id="field" x1="0" y1="0" x2="1" y2="1">{stops(f["field"])}</linearGradient>'
            f'<radialGradient id="boss" cx=".35" cy=".3" r=".75">{stops(f["boss"])}</radialGradient>'
            + handle_mask()
            # rust on the iron, not on the door's blue face
            + f'<mask id="shield" maskUnits="userSpaceOnUse" x="0" y="0" width="100" height="100"><path d="{OUT}" fill="#fff"/><circle cx="{CX}" cy="{CY}" r="14.5" fill="#000"/></mask>'
            + f'<mask id="fieldMask" maskUnits="userSpaceOnUse" x="0" y="0" width="100" height="100"><path d="{IN}" fill="#fff"/><circle cx="{CX}" cy="{CY}" r="20.5" fill="#000"/></mask>')
    rivets = "".join(f'<circle cx="{x}" cy="{y}" r="1.7" fill="url(#boss)" stroke="#000" stroke-opacity=".45" stroke-width=".35"/>' for x, y in RIVETS)
    body = (f'<path d="{OUT}" transform="translate(0 1.6)" fill="#000" fill-opacity="{f["shadow"]}"/>'
            f'<path d="{OUT}" fill="url(#rim)"/>'
            f'<path d="{IN}" fill="url(#field)"/>'
            + (mail_rings() if mail else "")
            + f'<circle cx="{CX}" cy="{CY}" r="20" fill="url(#rim)"/>'
            f'<circle cx="{CX}" cy="{CY}" r="14.5" fill="url(#face)" mask="url(#handle)"/>'
            + (rust_texture() if finish == "rust" else "")
            + f'<path d="{IN}" fill="none" stroke="#000" stroke-opacity=".45" stroke-width=".8"/>'
            f'<circle cx="{CX}" cy="{CY}" r="20" fill="none" stroke="#000" stroke-opacity=".45" stroke-width=".7"/>'
            f'<circle cx="{CX}" cy="{CY}" r="14.5" fill="none" stroke="#000" stroke-opacity=".5" stroke-width=".6"/>'
            f'<path d="{HIL}" fill="none" stroke="{f["hi"]}" stroke-opacity="{f["hi_op"]}" stroke-width=".9" stroke-linecap="round"/>'
            + rivets
            # The edge that keeps it apart from a dark backdrop
            + f'<path d="{OUT}" fill="none" stroke="#FFFFFF" stroke-opacity=".38" stroke-width=".9"/>')
    return svg(defs, body)


def flat(small=False, ink="#0F172A", accent="#2563EB"):
    """Two flat colours: the shield's outline and bolts in ink, the door in accent."""
    defs = handle_mask()
    sw = 9 if small else 6.5
    body = f'<path d="{OUT}" fill="none" stroke="{ink}" stroke-width="{sw}" stroke-linejoin="round"/>'
    if not small:
        body += "".join(f'<circle cx="{x}" cy="{y}" r="2.6" fill="{ink}"/>' for x, y in RIVETS)
    r = 22 if small else 13.5
    body += f'<circle cx="{CX}" cy="{CY}" r="{r}" fill="{accent}" mask="url(#handle)"/>' if not small else \
        f'<circle cx="{CX}" cy="{CY + 1}" r="{r}" fill="{accent}"/><circle cx="{CX}" cy="{CY + 1}" r="7" fill="#FFFFFF"/>'
    return svg(defs, body)


def badge():
    """The steel badge, as src/shell/LauncherMark.qml draws it (22 Dec 2026, the
    user's "A · Steel badge"), in its 18-unit space: a gunmetal shield round a
    light steel field, the round vault door in blue in a steel ring, and the
    white three-spoke handle, with a fine dark edge for light backdrops."""
    import math
    outline = [(9, 0.4), (16.6, 2.4), (16.6, 8.15), (16.6, 12.78, 13.2, 15.8, 9, 17.6),
               (4.8, 15.8, 1.4, 12.78, 1.4, 8.15), (1.4, 2.4)]
    hx, hy, ring_r, face_r = 9, 8.64, 4.14, 3.15

    def n(v):
        return f"{v:.3f}".rstrip("0").rstrip(".")

    def shield(s):
        sp = lambda v: 9 + (v - 9) * s
        d = f"M{n(sp(outline[0][0]))} {n(sp(outline[0][1]))}"
        for p in outline[1:]:
            d += (" C" + " ".join(n(sp(v)) for v in p)) if len(p) == 6 else f" L{n(sp(p[0]))} {n(sp(p[1]))}"
        return d + " Z"

    def lin(id_, x1, y1, x2, y2, st):
        return (f'<linearGradient id="{id_}" gradientUnits="userSpaceOnUse" x1="{n(x1)}" y1="{n(y1)}" x2="{n(x2)}" y2="{n(y2)}">'
                + stops(st) + "</linearGradient>")
    defs = (lin("gun", 1.4, 0.4, 16.6, 17.6, [(0, "#C9D2DE"), (.35, "#7C8899"), (.7, "#4A5361"), (1, "#262C36")])
            + lin("field", 3, 2, 15, 16, [(0, "#F1F5F9"), (1, "#9AA8BA")])
            + lin("ring", hx - ring_r, hy - ring_r, hx + ring_r, hy + ring_r, [(0, "#C9D2DE"), (.45, "#6B7686"), (1, "#262C36")])
            + f'<radialGradient id="face" gradientUnits="userSpaceOnUse" cx="{n(hx)}" cy="{n(hy)}" r="{n(face_r)}" '
              f'fx="{n(hx - 1)}" fy="{n(hy - 1.1)}" fr=".2">'
            + stops([(0, "#7DB4FF"), (.55, "#2F6FE8"), (1, "#173A9A")]) + "</radialGradient>")
    spokes, dots = "", ""
    for deg in (-90, 30, 150):
        a = math.radians(deg)
        x, y = hx + 2.15 * math.cos(a), hy + 2.15 * math.sin(a)
        spokes += f"M{n(hx)} {n(hy)} L{n(x)} {n(y)} "
        dots += f'<circle cx="{n(x)}" cy="{n(y)}" r=".64"/>'
    body = (f'<path d="{shield(1)}" fill="url(#gun)"/>'
            f'<path d="{shield(0.81)}" fill="url(#field)"/>'
            f'<circle cx="{n(hx)}" cy="{n(hy)}" r="{n(ring_r)}" fill="url(#ring)"/>'
            f'<circle cx="{n(hx)}" cy="{n(hy)}" r="{n(face_r)}" fill="url(#face)"/>'
            f'<path d="{shield(1)}" fill="none" stroke="#1B2029" stroke-opacity=".55" stroke-width=".55" stroke-linejoin="round"/>'
            f'<g fill="#FFFFFF"><path d="{spokes.strip()}" stroke="#FFFFFF" stroke-width=".82" stroke-linecap="round"/>'
            f'{dots}<circle cx="{n(hx)}" cy="{n(hy)}" r=".74"/></g>')
    return ('<svg xmlns="http://www.w3.org/2000/svg" width="36" height="36" viewBox="0 0 18 18">'
            f'<defs>{defs}</defs>{body}</svg>\n')


def svg(defs, body):
    return ('<svg xmlns="http://www.w3.org/2000/svg" width="100" height="100" viewBox="0 0 100 100">'
            f'<defs>{defs}</defs>{body}</svg>\n')


def prefixed(text, pre):
    """The same SVG with every id prefixed, to sit inside another picture."""
    import re as _re
    text = _re.sub(r'id="([^"]+)"', lambda m: f'id="{pre}{m.group(1)}"', text)
    return _re.sub(r'url\(#([^)]+)\)', lambda m: f'url(#{pre}{m.group(1)})', text)


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.dirname(os.path.abspath(__file__))
    files = {
        "zirah-mark-metal.svg": metal("steel"),
        "zirah-mark-rust.svg": metal("rust"),
        "zirah-mark-mail.svg": metal("steel", mail=True),
        "zirah-mark-flat.svg": flat(),
        "zirah-mark-flat-small.svg": flat(small=True),
        "zirah-mark-badge.svg": badge(),
    }
    for name, text in files.items():
        with open(os.path.join(out, name), "w") as fh:
            fh.write(text)
        print(name, len(text), "bytes")


if __name__ == "__main__":
    main()
