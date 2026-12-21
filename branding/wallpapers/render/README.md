# Zirah wallpaper renderer

The 3D wallpapers in `../renders/` are made by this small offline renderer.
Nothing is downloaded: every picture comes from the scene code in
`scenes.cpp`, and the output is deterministic on a given machine and
compiler (photon and pixel results do not depend on thread scheduling).

## Pictures

| Theme   | Files                                                          | Made by                   |
|---------|----------------------------------------------------------------|---------------------------|
| Frosted | `frosted-veil.jpg`, `frosted-pebbles.jpg`, `frosted-cascade.jpg` | `wallrender`, 3840x2400 |
| Glass   | `glass-orbs.jpg`, `glass-ribbon.jpg`, `glass-liquid.jpg`         | `wallrender`, 3840x2400 |
| Gel     | `gel-droplets.jpg`, `gel-swirl.jpg`, `gel-ripple.jpg`            | `wallrender`, 3840x2400 |
| Unix    | `unix-dunes.png`, `unix-slabs.png`, `unix-rings.png`             | `wallrender` 1920x1200, then `styler` |
| Gray    | `gray-spheres.png`, `gray-tiles.png`, `gray-swirl.png`           | `wallrender` 1920x1200, then `styler` |
| Mono    | `mono-knot.png`, `mono-pebbles.png`, `mono-ripple.png`           | `wallrender` 1920x1200, then `styler` |
| Modern (every theme) | `dusk.jpg`, `aurora.jpg`, `paper-hills.jpg`, `bloom.jpg`, `tide.jpg`, `prism.jpg` | `wallrender`, 3840x2400; `styler` on it for `unix-`/`gray-`/`mono-` |
| Technology (every theme) | `circuit.jpg`, `wafer.jpg`, `contours.jpg`, `signal.jpg` | `wallrender`, 3840x2400; `styler` on it for `unix-`/`gray-`/`mono-` |
| Classic, Technology | `unix-`/`gray-`/`mono-` of the museum and NASA pictures in `../art/` | `styler` on the crop the image build shows (`render-all.sh … art`) |

Modern themes are written as JPEG (quality 92); the classic themes as
paletted PNG (1-bit for Mono, 8-bit indexed for Gray and Unix), because
posterised and dithered pictures compress badly as lossy. The image build
converts both to WebP.

## Building

Needs a C++17 compiler, CMake and Qt 6 Gui (PNG/JPEG through QImage). The
styler also links the system `libwebp` when present, to read WebP input. In
the Zirah build VM:

```sh
limactl shell ferrix-build -- bash -c '
  cmake -S branding/wallpapers/render -B ~/wr/build -G Ninja &&
  ninja -C ~/wr/build'
```

(run from the repository root; any build directory works).

## Rendering

```sh
# everything: about 1.5 hours on the 6-core build VM. Measured per picture:
#   glass-orbs 4 min, glass-liquid 3, glass-ribbon 20, frosted-pebbles 3,
#   frosted-cascade 1.5, frosted-veil 17, gel-droplets 1, gel-swirl 18,
#   gel-ripple 3; each classic picture 1-4 min (almost all of it the render).
#   The groups' ten, on 2 threads of an M4 Mac: tide 1.5 min, dusk 2,
#   paper-hills 4.5 (the rest: see the end of render-all's output).
branding/wallpapers/render/render-all.sh ~/wr/build branding/wallpapers/renders [PREVIEW_DIR]
# or a few pictures
branding/wallpapers/render/render-all.sh ~/wr/build branding/wallpapers/renders "" glass-orbs mono-knot
```

`wallrender` on its own:

```
wallrender list
wallrender SCENE -o out.jpg|out.png [-w 3840 -h 2400] [--spp MIN MAX] [--photons SCALE]
           [--hdr save.pfm] [--from-hdr in.pfm] [--preview small.png]
           [--region X Y W H] [--exposure E] [--tonemap 0|1|2] [--contrast C] [--sat S]
wallrender sheet OUT.png COLS IN.png...     # contact sheet for reviewing drafts
wallrender crop IN OUT X Y W H              # 1:1 crop for checking detail
```

Handy while working on a scene: render small (`-w 720 -h 450 --spp 4 32
--photons 0.1`), save the HDR with `--hdr`, and re-grade it with `--from-hdr`
plus the `--exposure`/`--tonemap` overrides without re-rendering. `--region`
renders a full-resolution crop for checking detail.

## Classic versions of any picture: `styler`

```sh
styler INPUT OUTDIR NAME [--only unix|gray|mono] [--preview DIR] [--white FRACTION]
```

`--white` (default 0.99) is the share of the picture that stays darker than
white in the unix and mono looks; Dusk and Bloom use 0.999 and Aurora
0.9995, so a glow doesn't turn white with the bright spot inside it.

Reads PNG/JPEG (QImage) or WebP (system libwebp), crops to 16:10 and writes
`unix-NAME.png`, `gray-NAME.png` and `mono-NAME.png` at 3840x2400. Each
look is made at 1920x1200 and doubled with nearest-neighbour scaling, so one
classic pixel is two screen pixels:

- **unix**: posterised to 12 muted CDE-like slate and teal colours (nearest
  colour in Lab after compressing chroma), with granite grain where colours
  meet and a faint crosshatch (8-bit paletted PNG).
- **gray**: 8x8 Bayer ordered dither to the 216-colour web-safe cube (8-bit
  paletted PNG).
- **mono**: unsharp mask, levels and an S-curve, then Atkinson dithering to
  pure black and white (1-bit PNG).

## How the renderer works

- **Shapes** are signed distance functions (`geom.h`): spheres, rounded boxes,
  tori, round cones, superellipsoid pebbles, smooth unions, and a swept tube
  (`Sweep`) along a Catmull-Rom curve with a rounded-rectangle cross-section
  that can twist and change size. The sweep uses cubic Hermite segments with a
  Newton closest-point step, so its surface is smooth enough for glass, and a
  uniform grid with per-cell distance bounds for speed.
- **Materials** (`scene.h`): diffuse (optionally mirror-coated) and dielectric.
  A diffuse surface can take its glow (`emitFn`) and its mirror colour
  (`mirrorFn`) from where it is hit: contour lines, a wafer's film colours.
  Dielectrics have exact Fresnel, refraction with total internal reflection,
  dispersion (spectral sampling), Beer-Lambert absorption, optional surface
  roughness (frosted), and volume scattering with a glow term.
- **Light**: directional lights with soft shadows (sphere-traced penumbra;
  a light can be dimmed for direct light only, so a dark wall still shows
  bright caustics; a light can also be a beam, `mask` and `emitAt`, as in
  Prism),
  ambient light from the environment projected to spherical harmonics, SDF
  ambient occlusion, and "softbox" area lights in the environment for
  reflections.
- **Caustics and inner glow** come from a photon pass: photons are shot from
  each light through the glass, refracted and reflected with Fresnel and
  dispersion, and stored on the backdrop (an adaptive-width density estimate)
  and in a 3D grid inside scattering materials (gel and frosted glow).
- **Sampling**: low-discrepancy pixel, lens (depth of field) and wavelength
  samples, adaptive per-pixel sample counts, multithreaded with `std::thread`.
  Photon and pixel results do not depend on thread scheduling.
- **Post**: bloom, vignette, AgX / ACES / Khronos PBR Neutral tone mapping,
  saturation and contrast, film grain and TPDF dither against banding.

`render-all.sh` lists exactly how each published file was produced.

## Notes for editing scenes

- With the default camera (z = 16, 30 degree field of view) the frame spans
  about x -6.9..6.9 and y -4.3..4.3 at z = 0. Keep busy detail out of the top
  strip (top bar), the bottom centre (dock) and the right edge (desktop icons).
- SDFs that under-estimate distance (scaled by 0.8-0.9, warped shapes) are
  fine: hits are refined with several Newton steps before refraction.
- Glass on a dark wall only reads when it has something bright behind it:
  the Glass scenes use `auroraEmit`, a soft emissive light band on the wall.
