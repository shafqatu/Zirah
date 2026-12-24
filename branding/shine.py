#!/usr/bin/env python3
"""The crest's shine on the start-up screen (and while shutting down and
restarting): the blue field flashes teal and green like labradorite, as on
the sign-in screen and while logging out (src/ui/CrestMark.qml draws the same
flash live). Plymouth can't draw a gradient, so this draws the flash at
FRAMES places along its way, and zirah.script fades from one to the next.
Run by scripts/branding.sh in the build VM (it needs rsvg-convert).

    shine.py THEME_DIR

Writes THEME_DIR/shine-00.png ... shine-13.png: the crest's field, 182 x 182,
exactly as splash.png draws it (branding/splash.svg puts the crest at 30, 8,
240 px; so the frames sit at splash.png's 59, 37) with the flash at phase
P0 + i * STEP, cut to the field's circle. Phase is where the flash is along
the field's diagonal, bottom left (0) to top right (1); it's out of sight
before P0 - STEP and after the last frame + STEP.
"""
import os
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mark  # noqa: E402  (branding/mark.py, beside this file)

FRAMES, P0, P1 = 14, -0.13, 1.13    # (zirah.script's SHINE_N, SHINE_P0, SHINE_P1)
STEP = (P1 - P0) / (FRAMES - 1)
SCALE = 240 / 100                   # splash.svg draws the crest at 240 px (184 until 0.9.8)
BOX = 182                           # the field (r 37.5: 180 px) and a pixel to spare
OFF = (240 - BOX) / 2               # where the box starts in the crest's 240 px


def sheen(ph):
    """branding's flash at phase ph, as CrestMark.qml paints it."""
    def at(o):
        return f"{min(1, max(0, o)):.4f}"
    return ('<linearGradient id="sh" gradientUnits="userSpaceOnUse" x1="18" y1="82" x2="82" y2="18">'
            f'<stop offset="0" stop-color="#2DD4BF" stop-opacity="0"/>'
            f'<stop offset="{at(ph - .26)}" stop-color="#2DD4BF" stop-opacity="0"/>'
            f'<stop offset="{at(ph - .12)}" stop-color="#22D3EE" stop-opacity=".55"/>'
            f'<stop offset="{at(ph)}" stop-color="#34D399" stop-opacity=".85"/>'
            f'<stop offset="{at(ph + .12)}" stop-color="#4ADE80" stop-opacity=".45"/>'
            f'<stop offset="{at(ph + .26)}" stop-color="#4ADE80" stop-opacity="0"/>'
            f'<stop offset="1" stop-color="#4ADE80" stop-opacity="0"/></linearGradient>')


def frame(ph):
    u0, uw = OFF / SCALE, BOX / SCALE
    return (f'<svg xmlns="http://www.w3.org/2000/svg" width="{BOX}" height="{BOX}" viewBox="{u0:.4f} {u0:.4f} {uw:.4f} {uw:.4f}">'
            f'<defs>{mark.defs()}{mark.helmet_defs()}{sheen(ph)}'
            f'<clipPath id="field"><circle cx="50" cy="50" r="{mark.FIELD_R + 0.15}"/></clipPath></defs>'
            f'<g clip-path="url(#field)">{mark.e_under()}'
            f'<circle cx="50" cy="50" r="{mark.FIELD_R}" fill="url(#sh)"/>'
            f'{mark.crest_over()}</g></svg>\n')


def main():
    theme = sys.argv[1]
    with tempfile.TemporaryDirectory() as tmp:
        for i in range(FRAMES):
            src = os.path.join(tmp, f"shine-{i:02d}.svg")
            with open(src, "w") as fh:
                fh.write(frame(P0 + i * STEP))
            subprocess.run(["rsvg-convert", "-o", os.path.join(theme, f"shine-{i:02d}.png"), src], check=True)
    print(f"shine: {FRAMES} frames, phase {P0} to {P1}")


if __name__ == "__main__":
    main()
