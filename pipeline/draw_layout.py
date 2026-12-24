"""Draw a city's layout from above, to check it without opening Unreal: Saved/cities/<id>/map_<radius>.png

    .venv\\Scripts\\python pipeline/draw_layout.py warsaw [radius in metres]
"""
import json
import math
import sys

import numpy as np
from PIL import Image, ImageDraw

import cities

path = cities.folder(cities.chosen())
radius = next((float(a) for a in sys.argv[1:] if a[0].isdigit()), 150)
city = json.loads((path / "layout.json").read_text())
sites = json.loads((path / "sites.json").read_text())
size = 1500
scale = size / (2 * radius)
cx, cy = city["start"]
image = Image.new("RGB", (size, size), "#d8d8d2")
draw = ImageDraw.Draw(image)


def at(x, y):
    return size / 2 + (x - cx) * scale, size / 2 + (y - cy) * scale


COLOURS = {"asphalt": "#4a4d52", "pavement": "#bdb9b0", "plaza": "#c9a58a", "grass": "#7fa65f", "water": "#6d9ec4", "white": "#ffffff", "yellow": "#ffc400", "kerb": "#eeeae0"}
for name, mesh in city["meshes"].items():
    if mesh["surfaces"][0] not in COLOURS or name.startswith(("Kerbs", "Out")):
        continue
    data = (path / "meshes" / (name + ".bin")).read_bytes()
    points, faces = np.frombuffer(data, np.int32, 2)
    v = np.frombuffer(data, np.float32, points * 3, 8).reshape(-1, 3)[:, :2] / 100
    t = np.frombuffer(data, np.int32, faces * 3, 8 + points * 20).reshape(-1, 3)
    pixels = (v - (cx, cy)) * scale + size / 2
    corners = pixels[t]
    seen = (corners.max(1) > 0).all(1) & (corners.min(1) < size).all(1)
    for tri in corners[seen]:
        draw.polygon([tuple(p) for p in tri], fill=COLOURS[mesh["surfaces"][0]])
FAMILY = {"blue": "#2563c9", "grid": "#5b7fd0", "green": "#1f9a63", "creative": "#58b98a", "stone": "#8a7f72", "pale": "#b09a80", "hotel": "#b8683a", "homes": "#a04a90", "brick": "#a03028", "civic": "#6a6a6a"}
for b, s in zip(city["buildings"], sites):
    for wall in s["walls"]:
        draw.line([at(wall["p"]["x"], wall["p"]["y"]), at(wall["q"]["x"], wall["q"]["y"])], fill=FAMILY[b["family"]], width=max(1, int(0.8 * scale)))
    for way in s["ways"]:
        x, y = at(way["at"]["x"], way["at"]["y"])
        r = max(1, scale)
        draw.ellipse([x - r, y - r, x + r, y + r], fill="#00c08a")
MARKS = {"tree": ("#1d7a2c", 2.6), "lamp": ("#ffdd33", 0.8), "car": ("#101418", 0), "signal": ("#ff2222", 1), "planter": ("#8b4513", 1.2), "bench": ("#6633cc", 0.8)}
for name, (colour, r) in MARKS.items():
    for x, y, z, yaw, s in city["props"].get(name, []) if radius < 600 else []:
        px, py = at(x, y)
        if r:
            draw.ellipse([px - r * scale, py - r * scale, px + r * scale, py + r * scale], outline=colour, width=1)
        else:
            a = math.radians(yaw)
            d = (math.cos(a) * 2.3, math.sin(a) * 2.3)
            draw.line([at(x - d[0], y - d[1]), at(x + d[0], y + d[1])], fill=colour, width=max(1, int(1.9 * scale)))
draw.ellipse([size / 2 - 8, size / 2 - 8, size / 2 + 8, size / 2 + 8], fill="#00e5ff", outline="#000000")
image.save(path / f"map_{radius:.0f}.png")
print(path / f"map_{radius:.0f}.png")
