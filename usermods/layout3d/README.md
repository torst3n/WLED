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
Requirements: grouping 1, spacing 0, no mirror, no segment offset. Best used with a 1D segment covering all LEDs.
