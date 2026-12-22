"""Draw Saved/seattle.json from above, to check a layout without opening Unreal: Saved/seattle_<radius>.png

    .venv\\Scripts\\python pipeline/draw_layout.py [radius in metres]
"""
import json
import math
import sys
from pathlib import Path

from PIL import Image, ImageDraw

saved = Path(__file__).resolve().parent.parent / "Saved"
radius = float(sys.argv[1]) if len(sys.argv) > 1 else 150
city = json.loads((saved / "seattle.json").read_text())
size = 1500
scale = size / (2 * radius)
cx, cy = city["start"]
image = Image.new("RGB", (size, size), "#d8d8d2")
draw = ImageDraw.Draw(image)


def at(x, y):
    return size / 2 + (x - cx) * scale, size / 2 + (y - cy) * scale


COLOURS = {"asphalt": "#4a4d52", "pavement": "#bdb9b0", "plaza": "#c9a58a", "grass": "#7fa65f", "water": "#6d9ec4", "white": "#ffffff",
           "yellow": "#ffc400", "kerb": "#eeeae0"}
for name, mesh in city["meshes"].items():
    if mesh["material"] not in COLOURS or name == "Kerbs":
        continue
    v, t = mesh["v"], mesh["t"]
    for i in range(0, len(t), 3):
        pts = [at(v[k][0] / 100, v[k][1] / 100) for k in t[i:i + 3]]
        if any(0 < x < size and 0 < y < size for x, y in pts) or name.startswith(("Road", "Walk")):
            draw.polygon(pts, fill=COLOURS[mesh["material"]])
FAMILY = {"blue": "#2563c9", "grid": "#5b7fd0", "green": "#1f9a63", "creative": "#58b98a", "stone": "#8a7f72", "pale": "#b09a80",
          "hotel": "#b8683a", "homes": "#a04a90", "brick": "#a03028", "civic": "#6a6a6a"}
for b in city["buildings"]:
    low = min((p[2] for places in b["pieces"].values() for p in places), default=0)
    for name, places in b["pieces"].items():
        long = 4 if "Corner" not in name else 0
        for x, y, z, yaw, wide, tall in places:
            if z > low + 0.1:
                continue
            a = math.radians(yaw)
            d = (math.sin(a) * wide * long, -math.cos(a) * wide * long)
            draw.line([at(x, y), at(x + d[0], y + d[1])], fill="#ffffff" if "Door" in name else FAMILY[b["family"]], width=5)
            if not long:
                draw.ellipse([at(x, y)[0] - 3, at(x, y)[1] - 3, at(x, y)[0] + 3, at(x, y)[1] + 3], fill="#000000")
    for x, y, z, w, h, yaw in b["posts"]:
        draw.ellipse([at(x, y)[0] - 4, at(x, y)[1] - 4, at(x, y)[0] + 4, at(x, y)[1] + 4], outline="#ff00ff", width=2)
MARKS = {"tree": ("#1d7a2c", 2.6), "lamp": ("#ffdd33", 0.8), "car": ("#101418", 0), "signal": ("#ff2222", 1), "planter": ("#8b4513", 1.2), "bench": ("#6633cc", 0.8)}
for name, (colour, r) in MARKS.items():
    for x, y, z, yaw, s in city["props"].get(name, []):
        if r:
            px, py = at(x, y)
            draw.ellipse([px - r * scale, py - r * scale, px + r * scale, py + r * scale], outline=colour, width=2)
        else:
            a = math.radians(yaw)
            d = (math.cos(a) * 2.3, math.sin(a) * 2.3)
            draw.line([at(x - d[0], y - d[1]), at(x + d[0], y + d[1])], fill=colour, width=int(1.9 * scale))
for room in city["rooms"].values():
    a = math.radians(room["yaw"])
    out, d = (math.cos(a), math.sin(a)), (math.sin(a), -math.cos(a))
    corners = [(room["at"][0] - out[0] * k + d[0] * j * room["half"], room["at"][1] - out[1] * k + d[1] * j * room["half"])
               for k, j in ((0, -1), (0, 1), (14, 1), (14, -1))]
    draw.polygon([at(*c) for c in corners], outline="#ff6600", width=4)
draw.ellipse([size / 2 - 8, size / 2 - 8, size / 2 + 8, size / 2 + 8], fill="#00e5ff", outline="#000000")
path = saved / f"seattle_{radius:.0f}.png"
image.save(path)
print(path)
