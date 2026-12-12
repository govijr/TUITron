#!/usr/bin/env python3
"""Makes land.inc from Natural Earth's ne_50m_land.geojson, which is in the public domain.

    python3 -I make_land.py <ne_50m_land.geojson> land.inc

Each row is half a degree of latitude, from north to south. Its numbers are the lengths of
runs of sea, land, sea and so on, in half degrees from 180 degrees west, so each row adds up to 720.
"""
import json
import math
import sys

W, H = 720, 360


def rings(geometry):
    if geometry["type"] == "Polygon":
        yield from geometry["coordinates"]
    elif geometry["type"] == "MultiPolygon":
        for polygon in geometry["coordinates"]:
            yield from polygon
    else:
        raise ValueError("unexpected shape: " + geometry["type"])


def main(source, target):
    with open(source, encoding="utf-8") as f:
        features = json.load(f)["features"]
    crossings = [[] for _ in range(H)]
    small = []
    for feature in features:
        for ring in rings(feature["geometry"]):
            pts = [(float(p[0]), float(p[1])) for p in ring]
            if not all(-180.001 <= x <= 180.001 and -90.001 <= y <= 90.001 for x, y in pts):
                raise ValueError("a point isn't on the map")
            xs, ys = [p[0] for p in pts], [p[1] for p in pts]
            if max(xs) - min(xs) < 1 and max(ys) - min(ys) < 1:
                small.append((sum(xs) / len(xs), sum(ys) / len(ys), (max(xs) - min(xs)) * (max(ys) - min(ys))))
            # Count where each edge crosses the middle of a row. Holes, such as the
            # Caspian Sea, are rings too, so they come out as sea.
            for (x0, y0), (x1, y1) in zip(pts, pts[1:] + pts[:1]):
                if y0 == y1:
                    continue
                first = max(0, math.floor((90 - max(y0, y1)) * 2 - 0.5))
                last = min(H - 1, math.ceil((90 - min(y0, y1)) * 2 - 0.5))
                for row in range(first, last + 1):
                    y = 90 - (row + 0.5) / 2
                    if (y0 > y) != (y1 > y):
                        crossings[row].append(x0 + (y - y0) / (y1 - y0) * (x1 - x0))
    grid = []
    for row in crossings:
        row.sort()
        cells = [0] * W
        for a, b in zip(row[::2], row[1::2]):
            for x in range(max(0, math.ceil((a + 180) * 2 - 0.5)), min(W, math.ceil((b + 180) * 2 - 0.5))):
                cells[x] = 1
        grid.append(cells)
    # Islands can fall between the points. Keep all but the tiniest.
    for x, y, size in small:
        if size >= 0.02:
            grid[min(H - 1, int((90 - y) * 2))][min(W - 1, int((x + 180) * 2))] = 1
    with open(target, "w", encoding="ascii") as f:
        f.write("// Made by make_land.py from Natural Earth's public domain map. Don't edit it.\n")
        for cells in grid:
            runs, value, count = [], 0, 0
            for c in cells:
                if c != value:
                    runs.append(count)
                    value, count = c, 0
                count += 1
            f.write(",".join(map(str, runs + [count])) + ",\n")
    area = sum(math.cos(math.radians(90 - (i + 0.5) / 2)) * sum(r) for i, r in enumerate(grid))
    whole = sum(math.cos(math.radians(90 - (i + 0.5) / 2)) * W for i in range(H))
    print(f"{100 * area / whole:.1f}% of the Earth is land")


if __name__ == "__main__":
    main(*sys.argv[1:])
