#!/usr/bin/env python3
"""Convert a MariMapper 3D CSV export into WLED layout3d files.

Input : CSV with columns index,x,y,z,... (indices may have gaps, they are interpolated)
Output: layout3d.json        compact 3D positions for the usermod (uint8 x,y,z per LED)
        ledmap-front.json    2D ledmap, front view (x vs. height)
        ledmap-cylinder.json 2D ledmap, unwrapped cylinder (angle vs. height)

Usage:  python3 csv_to_layout3d.py map.csv --count 300 --out layouts/grosser-baum [--preview]

Requires python3 + numpy (matplotlib only for --preview).
"""
import argparse
import csv
import json
import sys
from pathlib import Path

import numpy as np


def load_positions(csv_path, count, height_axis=1):
    """Return (n,3) float positions: columns x, y(height 0..1), z; trunk on x=z=0.

    The CSV axis `height_axis` is the vertical one. A linear fit of the trunk centre line
    per height is subtracted, and the tree is flipped if needed so that it narrows
    towards the top (LED 0 = bottom). Height is scaled to 0..1.
    """
    with open(csv_path, newline="") as f:
        rows = list(csv.DictReader(f))
    if not rows:
        raise SystemExit("CSV contains no rows")
    known = {int(r["index"]): [float(r[k]) for k in "xyz"] for r in rows}
    ids = np.array(sorted(i for i in known if 0 <= i < count))
    if len(ids) < 2:
        raise SystemExit("need at least two valid LED rows")
    pts = np.array([np.interp(np.arange(count), ids, [known[i][a] for i in ids]) for a in range(3)]).T
    h = pts[:, height_axis]
    other = [a for a in range(3) if a != height_axis]
    centre = np.column_stack([np.polyval(np.polyfit(h[ids], pts[ids, a], 1), h) for a in other])
    plane = pts[:, other] - centre
    if np.corrcoef(np.linalg.norm(plane, axis=1), h)[0, 1] > 0:  # tree must narrow towards the top
        h = -h
    scale = np.ptp(h)
    return np.column_stack([plane[:, 0] / scale, (h - h.min()) / scale, plane[:, 1] / scale])


def to_uint8(pos):
    """Common scale for all axes; y 0..255 bottom..top, x/z centred on 128."""
    radius = np.hypot(pos[:, 0], pos[:, 2]).max()
    span = max(np.ptp(pos[:, 1]), 2 * radius)
    k = 255.0 / span
    x = np.clip(np.round(128 + pos[:, 0] * k), 0, 255)
    z = np.clip(np.round(128 + pos[:, 2] * k), 0, 255)
    y = np.clip(np.round((pos[:, 1] - pos[:, 1].min()) * k), 0, 255)
    return np.column_stack([x, y, z]).astype(int)


def place_unique(cells, width, height, wrap_x=False):
    """cells: (n,2) float target (col,row). Returns map list of size width*height (-1 empty).
    Collisions are resolved by moving the LED to the nearest free cell."""
    grid = [-1] * (width * height)
    order = np.argsort(np.arange(len(cells)))  # deterministic: LED order
    for led in order:
        cx = int(np.clip(round(cells[led][0]), 0, width - 1))
        cy = int(np.clip(round(cells[led][1]), 0, height - 1))
        best, best_d = None, None
        for radius in range(0, max(width, height)):
            for dy in range(-radius, radius + 1):
                for dx in range(-radius, radius + 1):
                    if max(abs(dx), abs(dy)) != radius:
                        continue
                    x, y = cx + dx, cy + dy
                    if wrap_x:
                        x %= width
                    if not (0 <= x < width and 0 <= y < height) or grid[y * width + x] != -1:
                        continue
                    d = dx * dx + dy * dy
                    if best is None or d < best_d:
                        best, best_d = (x, y), d
            if best is not None:
                break
        if best is None:
            raise SystemExit("ledmap grid too small for %d LEDs" % len(cells))
        grid[best[1] * width + best[0]] = int(led)
    return grid


def front_map(pos, width, height):
    r = np.hypot(pos[:, 0], pos[:, 2]).max()
    cols = (pos[:, 0] / (2 * r) + 0.5) * (width - 1)
    rows = (1 - pos[:, 1] / pos[:, 1].max()) * (height - 1)
    return place_unique(np.column_stack([cols, rows]), width, height)


def cylinder_map(pos, width, height):
    ang = np.arctan2(pos[:, 0], pos[:, 2])  # same convention as the usermod: atan2(x, z)
    cols = ((ang / (2 * np.pi)) % 1.0) * width
    rows = (1 - pos[:, 1] / pos[:, 1].max()) * (height - 1)
    return place_unique(np.column_stack([cols, rows]), width, height, wrap_x=True)


def write_json(path, obj):
    with open(path, "w") as f:
        json.dump(obj, f, separators=(",", ":"))
    print("wrote", path)


def preview(pos, out):
    try:
        import matplotlib
        matplotlib.use("Agg")
        import matplotlib.pyplot as plt
    except ImportError:
        print("matplotlib missing, skipping preview")
        return
    fig, axes = plt.subplots(1, 3, figsize=(12, 5))
    c = np.arange(len(pos))
    for ax, (a, b, title) in zip(axes, [(0, 1, "front (x/height)"), (2, 1, "side (z/height)"), (0, 2, "top (x/z)")]):
        ax.scatter(pos[:, a], pos[:, b], c=c, s=8, cmap="viridis")
        ax.set_aspect("equal")
        ax.set_title(title)
    fig.tight_layout()
    fig.savefig(out, dpi=100)
    print("wrote", out)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("csv")
    ap.add_argument("--count", type=int, default=300, help="number of LEDs (default 300)")
    ap.add_argument("--out", default=".", help="output directory")
    ap.add_argument("--height-axis", type=int, default=1, choices=[0, 1, 2], help="CSV axis that is vertical (default 1 = y)")
    ap.add_argument("--front", default="24x32", help="front ledmap size WxH")
    ap.add_argument("--cylinder", default="32x30", help="cylinder ledmap size WxH")
    ap.add_argument("--preview", action="store_true", help="write preview.png (needs matplotlib)")
    args = ap.parse_args()

    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    pos = load_positions(args.csv, args.count, args.height_axis)
    xyz = to_uint8(pos)
    write_json(out / "layout3d.json", {"v": 1, "n": args.count, "shape": "cone", "xyz": xyz.flatten().tolist()})

    fw, fh = (int(v) for v in args.front.lower().split("x"))
    cw, ch = (int(v) for v in args.cylinder.lower().split("x"))
    write_json(out / "ledmap-front.json", {"n": "Baum vorne", "width": fw, "height": fh, "map": front_map(pos, fw, fh)})
    write_json(out / "ledmap-cylinder.json", {"n": "Baum Zylinder", "width": cw, "height": ch, "map": cylinder_map(pos, cw, ch)})
    if args.preview:
        preview(pos, out / "preview.png")


if __name__ == "__main__":
    sys.exit(main())
