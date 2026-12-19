# layout3d

3D LED coordinates for WLED, plus 3D and Christmas effects (MoonLight-style, written from scratch).

## Build

Environment `esp32dev_3d` (in `platformio.ini`): `pio run -e esp32dev_3d`.
For other environments add `layout3d` to `custom_usermods`.

## Layout file

Upload `/layout3d.json` via `http://<ip>/edit`:

    {"v":1,"n":300,"shape":"cone","xyz":[x0,y0,z0,x1,y1,z1,...]}

All values 0..255, physical LED order. `y` = height (0 bottom), `x`/`z` horizontal, trunk at 128/128.
Create it from a MariMapper CSV with `tools/layout3d/csv_to_layout3d.py` (see `layouts/grosser-baum/`).
Without a file a synthetic 7-turn cone is generated for the strip length (Info page says so).
Reload: usermod settings "reload" checkbox or `{"layout3d":{"reload":true}}` on `/json/state`.
Max 2048 LEDs, file max 40 kB.

## Modifiers (usermod settings, also settable at `/json/state` under `layout3d`, volatile there)

`rotateSpeed` (deg/s, 0 = off), `rotateOffset` (0..359), `tilt` (0..90, around x), `mirrorX`, `flipY`,
`centreX`/`centreZ` (-127..127). Spin, tilt, mirror and flip are applied to the coordinates effects see.

## API (`layout3d.h`)

`loaded()`, `count()`, `get(phys)` -> `P{x,y,z,h,a,r}`, `physicalIndexForSegmentPixel(seg, i)`, `Mapper`.
Segment pixel -> physical LED: `start + i` (reverse respected), then the active ledmap
(`strip.getMappedPixelIndex`). For 2D segments the virtual pixel `x + y*W` is used with the 2D logical index.
Requirements: grouping 1, spacing 0, no mirror, no segment offset (reverse, reverse_y and transpose are handled). Best used with a 1D segment covering all LEDs.

## Effects

All effects are registered with `strip.addEffect(255, ...)` (normal WLED effects: presets, playlists, palettes).
Flag `12`: they run on 1D segments (main case) and on 2D segments (virtual pixel `x + y*W` -> physical LED).
Default sliders are tuned for the 300 LED tree.

3D (`fx_3d.cpp`): `3D Ebenen`, `3D Kugel`, `3D Feenstaub` (surface-band ripples, default palette Jul),
`3D Regen`, `3D Nebel`, `3D Polarlicht`, `3D Sternenhimmel`, `3D Feuerwerk`.

Christmas (`fx_xmas.cpp`): `Xmas Schneefall`, `Xmas Zuckerstange`, `Xmas Christbaumkugeln`,
`Xmas Stern von Bethlehem`, `Xmas Goldgirlande`, `Xmas Leuchtturm`, `Xmas Kerzenschein`,
`Xmas Schneekugel`, `Xmas Baum schmuecken`.

Effect time is in "scaled seconds" (speed 127 = 1 per second, accumulated per frame). Distances are in layout units (0..255).
`tools/layout3d/preview_effects.py` is a Python port of the formulas that renders GIFs on the real tree:

    python3 tools/layout3d/preview_effects.py [--out dir/] [effect-slug ...]

Keep the Python and C++ formulas in sync when you change an effect (noise and random numbers differ).

Calm evening effects (`fx_calm.cpp`, prefix `Ruhig`; slow, soft, no hard flashing, tree mostly lit; at default speed nothing
changes faster than a few seconds): `Ruhig Warmes Gluehen` (warm white / palette, slow 3D noise brightness),
`Ruhig Lichterkette` (fixed palette colour per LED with subtle breathing, check: warm white),
`Ruhig Farbverlauf` (height gradient drifting up, ~2 min per cycle), `Ruhig Sanfte Drehung` (palette by angle, ~50 s per turn, twist),
`Ruhig Winternacht` (dim indigo, a few stars fade up and down), `Ruhig Gluehwuermchen` (amber base, LEDs swell to gold, clustered by 3D noise).

Rainbow effects (`fx_rainbow.cpp`, prefix `Regenbogen`; true HSV rainbow, check `Palette` uses the segment palette instead):
`Regenbogen Aufsteigend` (bands rising up the tree), `Regenbogen Spirale` (angle + height twist, 1-5 repetitions, rotating),
`Regenbogen Kugelwellen` (rainbow spheres expanding from a wandering centre inside the tree), `Regenbogen Drehscheibe`
(rainbow plane rotating around the trunk with a slow height tilt), `Regenbogen Funkeln` (dim shifting rainbow with bright rainbow sparkles, ~0.5 s fade).
Also in this file: `Xmas Candy Stick` (white base, thick red helical stripes with a thin dark-red pinstripe, soft edges, 15 s per turn,
moving white shine; sliders: speed, stripe count, width, twist; check "Eigene Farben" uses colours 1/2). Unlike `Xmas Zuckerstange` it has few, wide stripes.
