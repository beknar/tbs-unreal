"""Lay out one mapped city from the browser game's map. Needs Shapely and numpy, not Unreal.

    .venv\\Scripts\\python pipeline/city_layout.py warsaw      writes Saved/cities/warsaw and checks it

Map metres (x east, z south) become Unreal centimetres (X = x, Y = z), which keeps every angle.
Every building gets real wall pieces from the City pack, a front door that opens and a plain twin with
a window pattern. Buildings are grouped by the streaming squares: the game brings in a square's real walls
near the player and shows its twins beyond that, so the avenues always end in a skyline. Roofs never change.

Wall pieces follow building_kit.py: a panel runs 4 m along the wall from its pivot. Here a wall can
be any length and meet the next at any angle, so panels stretch a little to fit, square corners
use the pack's corner pieces, and other corners get a post.
"""
import hashlib
import json
import math
import random
import sys
import time
import zlib
from collections import defaultdict

import numpy as np
import shapely
import shapely.affinity
import shapely.ops
from shapely import LineString, Point, Polygon, STRtree
from shapely.ops import unary_union

import cities
from city_edge import continued, outskirts, rim, sea
from seattle_rooms import rooms

CITY = cities.chosen()
HERE = cities.PLACES[CITY]
repo = cities.REPO
MAP = repo / "data" / CITY / "map.json"
EXTENT = HERE["half"]                         # mapped half-width
EDGE, TILE = EXTENT + 200, HERE["tile"]       # half-width of the ground, ground tile
KERB, SLAB = 0.15, 0.16
PARKING = 2.3               # kerb lane added to each side of a real street
START = HERE["start"]
SQUARE = 4                  # degrees a corner may be off 90 and still take a corner piece
LARGE = 100                 # a building this long streams by itself
SHAFT = 1.46                # half the hole a lift moves through
TOWER, SHOP = "w363046817", "w363046825"    # Seattle's Century Square and Urban Outfitters, furnished by hand
PYRAMID = "w375076234"      # the Louvre's


def quarters(area, size, cells=None):
    """A shape cut into squares, as {(i, j): piece}. Halving it again and again is far faster than one cut for each square."""
    if area.is_empty:
        return {}
    x0, y0, x1, y1 = cells or (*(math.floor(k / size) for k in area.bounds[:2]), *(math.ceil(k / size) for k in area.bounds[2:]))
    if x1 - x0 <= 1 and y1 - y0 <= 1:
        return {(x0, y0): area}
    if x1 - x0 >= y1 - y0:
        at = (x0 + x1) // 2
        halves = (x0, y0, at, y1), (at, y0, x1, y1)
    else:
        at = (y0 + y1) // 2
        halves = (x0, y0, x1, at), (x0, at, x1, y1)
    found = {}
    for half in halves:
        # Only faces count: a cut along an edge also leaves lines.
        cut = area.intersection(shapely.box(*(k * size for k in half)))
        found |= quarters(shapely.MultiPolygon([p for p in shapely.get_parts(cut) if p.geom_type == "Polygon" and p.area > 1e-4]), size, half)
    return found


def tile_of(x, y):
    return f"{math.floor(x / TILE)}_{math.floor(y / TILE)}"


USES = ["Office", "Hotel", "Restaurant", "Police", "Bank", "Department Store", "Shopping Center", "Street Retail", "Apartments",
        "Condominiums", "Warehouse"]


def title(s):
    return s.get("name") or f"{USES[s['type']]} {s['id'][-4:]}"


def seed(text):
    return zlib.crc32(text.encode())


# ---------------------------------------------------------------- wall families
A, B, C, D, E = ("SM_MM00256_", "SM_MM00252-", "SM_MM00255_", "SM_MM00255-", "SM_MM00251-Building_04_")
H2, S, F, W, V = ("SM_MM00249_Building_02_", "SM_MM00250_", "SM_MM00253_", "SM_MM00257_", "SM_MM00254_")


class Family:
    def __init__(self, ground, base, door, base_corner, upper, rows, corner, trim, trim_corner, post, blue=False, middle=None):
        self.ground, self.base, self.door, self.base_corner = ground, base, door, base_corner
        self.upper, self.rows, self.corner = upper, rows, corner
        self.trim, self.trim_corner, self.post, self.blue, self.middle = trim, trim_corner, post, blue, middle


FAMILIES = {
    "blue": Family(6, A + "Ground_Window_01", A + "Ground_Door_04", A + "Ground_Corner_Right", 4,
                   [[A + "First_Window_01"]] * 7 + [[A + "First_Window_02"]], A + "First_Corner_Right_01",
                   A + "Rooftop_Trim", A + "Rooftop_Trim_Corner_Right", "metal", True),
    "grid": Family(7, B + "GroundFloor_H_Windows_01", B + "GroundFloor_H_Door_02", B + "GroundFloor_H_Corner", 2,
                   [[B + "GroundFloor_2M_Windows"]], B + "GroundFloor_2M_Corner",
                   B + "Roof_Trim_01", B + "Roof_Trim_01_Corner", "metal", True),
    "green": Family(6, C + "Ground_H_Window_01", C + "Ground_H_Door_01", D + "Ground_H_Corner_Right", 4,
                    [[C + "First_Window_01", C + "First_Window_01", C + "First_Window_03"]], C + "First_Corner_Right_01",
                    C + "Rooftop_Trim", C + "Rooftop_Trim_Corner_Right", "metal"),
    "creative": Family(3, D + "Ground_Window_03", D + "Ground_Door_03", C + "Ground_Corner_Right", 4,
                       [[f"{D}First_Window_0{n}" for n in row] for row in ([5, 4, 7], [6, 5, 8], [4, 6, 5], [7, 5, 6])],
                       D + "First_Corner_Right_04", C + "Rooftop_Trim", C + "Rooftop_Trim_Corner_Right", "metal"),
    "stone": Family(6, S + "Ground_Window_01", S + "Ground_Door_01", S + "Ground_Corner_Right", 4,
                    [[E + "First_Window", E + "First_Window_2"]], E + "Corner_Right",
                    E + "Roof_Trim", E + "Roof_Trim_Corner_Right", "concrete"),
    "pale": Family(6, S + "Ground_Window_01", S + "Ground_Door_02", S + "Ground_Corner_Right", 4,
                   [[S + "First_Window_02", S + "First_Window_01"]], S + "First_Corner_Right",
                   E + "Roof_Trim", E + "Roof_Trim_Corner_Right", "concrete"),
    "hotel": Family(4, H2 + "Ground_Wall_2", H2 + "Ground_Door", H2 + "Wall_Corner_Right", 4,
                    [[H2 + "Window", H2 + "Window_2"]], H2 + "Wall_Corner_Right_Short",
                    H2 + "Roof_Trim_Tall", H2 + "Roof_Trim_Tall_Right_Corner", "concrete"),
    "homes": Family(6, F + "Ground_Window_01", F + "Ground_Door_01", F + "Ground_Corner_Right", 4,
                    [[F + "First_Window_003_Vista", F + "First_Window_01"], [F + "First_Window_01", F + "First_Window_003_Vista"]],
                    F + "First_Corner_Right", E + "Roof_Trim", E + "Roof_Trim_Corner_Right", "concrete"),
    "brick": Family(6, W + "Ground_Window", W + "Ground_Door_01", W + "Ground_Corner_Right", 3,
                    [[W + "First_Window_01", W + "First_Window_03"]], W + "First_Corner_Right",
                    W + "Rooftop_Trim", W + "Rooftop_Trim_Corner_Right", "brick",
                    middle=(W + "Middle_Trim", W + "Middle_Trim_Corner_Right")),
    "civic": Family(6, S + "Ground_Window_02_Low", S + "Ground_Door_02", S + "Ground_Corner_Right", 4,
                    [[V + "First_Window"]], V + "First_Corner_Right",
                    V + "Rooftop_Trim", V + "Rooftop_Trim_Corner_Right", "concrete"),
}
FAMILIES["civic"].base = S + "Ground_Window_01"
CHOSEN = {TOWER: "blue", SHOP: "pale", "w397021768": "blue", "w363046830": "grid", "w232078049": "homes",
          "w363046826": "brick", "w450041361": "creative", "w363046821": "hotel", "w363046824": "stone"}


def family(s):
    if s["id"] in CHOSEN:
        return CHOSEN[s["id"]]
    n, h, made = seed(s["id"]), s["height"], s.get("material") or ""
    if "brick" in made:
        return "brick"
    if HERE["looks"]:
        if "glass" in made and h > 9:
            return ("blue", "green")[n % 2]
        if any(k in made for k in ("stone", "marble")):
            return ("stone", "pale", "civic")[n % 3]
        row = HERE["looks"][0 if h <= 9.5 else 1 if h <= 25 else 2 if h <= 70 else 3]
        return row[n % len(row)]
    if h > 70:
        return ("blue", "grid", "green", "blue")[n % 4]
    if h > 25:
        return ("green", "stone", "hotel", "homes", "pale", "civic", "grid", "brick")[n % 8]
    if h > 9.5:
        return ("brick", "stone", "hotel", "creative", "pale")[n % 5]
    return ("creative", "hotel")[n % 2]


def roof_look(s):
    """The surface nearest to the map's roof colour."""
    said = (s.get("roofColor") or "").lower()
    if len(said) == 7 and said[0] == "#":
        r, g, b = (int(said[i:i + 2], 16) for i in (1, 3, 5))
        return "tiles_red" if r > 1.25 * max(g, b) else "tiles_green" if g > 1.12 * max(r, b) else "tiles_grey"
    if said:
        return "tiles_red" if any(k in said for k in ("red", "brown", "maroon", "orange")) else "tiles_green" if "green" in said else "tiles_grey"
    return {"warsaw": "tiles_red", "berlin": "tiles_red", "paris": "zinc"}.get(CITY) or ("tiles_green", "tiles_grey", "tiles_red")[seed(s["id"]) % 3]


# ---------------------------------------------------------------- geometry helpers
def clean(ring, keep=None):
    """A ring without doubled or nearly straight corners."""
    pts = [tuple(p) for p in ring]
    if pts[0] == pts[-1]:
        pts.pop()
    changed = True
    while changed and len(pts) > 3:
        changed = False
        for i, b in enumerate(pts):
            a, c = pts[i - 1], pts[(i + 1) % len(pts)]
            if math.dist(a, b) < 0.4 or LineString([a, c]).distance(Point(b)) < 0.15:
                pts.pop(i)
                changed = True
                break
    return pts


def outline(rings):
    poly = Polygon(clean(rings[0]), [clean(r) for r in rings[1:] if len(r) > 2])
    if not poly.is_valid:
        poly = max(shapely.get_parts(poly.buffer(0)), key=lambda p: p.area)
    # Outer rings run clockwise, so a wall's outside is always on the same hand.
    return shapely.orient_polygons(poly, exterior_cw=True)


def edges(ring):
    pts = list(ring.coords)[:-1]
    n = len(pts)
    rows = []
    for i in range(n):
        p, q = pts[i], pts[(i + 1) % n]
        length = math.dist(p, q)
        rows.append({"p": p, "q": q, "len": length, "d": ((q[0] - p[0]) / length, (q[1] - p[1]) / length)})
    for i, e in enumerate(rows):
        f = rows[(i + 1) % n]
        turn = math.degrees(math.atan2(e["d"][0] * f["d"][1] - e["d"][1] * f["d"][0], e["d"][0] * f["d"][0] + e["d"][1] * f["d"][1]))
        e["turn"] = turn                    # negative: an outside corner
        e["square"] = abs(turn + 90) <= SQUARE and e["len"] > 2.7 and f["len"] > 2.7
        e["out"] = (-e["d"][1], e["d"][0])
        e["yaw"] = math.degrees(math.atan2(e["out"][1], e["out"][0]))
    return rows


def triangles(poly):
    """Constrained triangles of a polygon, holes included, as (points, indices) facing up in Unreal."""
    found = [p for p in shapely.get_parts(shapely.constrained_delaunay_triangles(poly)) if p.geom_type == "Polygon"]
    if not found:
        return [], []
    c = shapely.get_coordinates(found).reshape(-1, 4, 2)[:, :3]
    turn = (c[:, 1, 0] - c[:, 0, 0]) * (c[:, 2, 1] - c[:, 0, 1]) - (c[:, 1, 1] - c[:, 0, 1]) * (c[:, 2, 0] - c[:, 0, 0])
    c[turn < 0] = c[turn < 0][:, [0, 2, 1]]
    return [tuple(p) for p in c.reshape(-1, 2).tolist()], list(range(3 * len(c)))


class Mesh:
    """Triangles in centimetres with UVs in metres. (b - a) x (c - a) points out of the face. Each triangle has a surface."""

    def __init__(self, material, collide=True):
        self.material, self.collide = material, collide
        self.surfaces, self.now = [material], 0
        self.v, self.t, self.uv, self.slots = [], [], [], []

    def on(self, surface):
        """What follows is made of this."""
        if surface not in self.surfaces:
            self.surfaces.append(surface)
        self.now = self.surfaces.index(surface)
        return self

    def flat(self, poly, z, down=False):
        for part in shapely.get_parts(poly):
            if part.geom_type != "Polygon" or part.area < 0.02:
                continue
            pts, idx = triangles(part)
            self.sheet(pts, idx, z, down)

    def sheet(self, pts, idx, z, down=False):
        base, z = len(self.v), z * 100
        self.v += [(x * 100, y * 100, z) for x, y in pts]
        self.uv += pts
        for i in range(0, len(idx), 3):
            a, b, c = idx[i:i + 3]
            self.t += (base + a, base + b, base + c) if not down else (base + a, base + c, base + b)
        self.slots += [self.now] * (len(idx) // 3)

    def face(self, *points):
        """One triangle through points in metres."""
        base = len(self.v)
        self.v += [(x * 100, y * 100, z * 100) for x, y, z in points]
        self.uv += [(x, y) for x, y, _ in points]
        self.t += (base, base + 1, base + 2)
        self.slots.append(self.now)

    def wall(self, p, q, z0, z1, u0=0, flip=False):
        """A quad whose face points to the outside of a clockwise ring running p to q."""
        length, base = math.dist(p, q), len(self.v)
        self.v += [(p[0] * 100, p[1] * 100, z0 * 100), (q[0] * 100, q[1] * 100, z0 * 100),
                   (q[0] * 100, q[1] * 100, z1 * 100), (p[0] * 100, p[1] * 100, z1 * 100)]
        self.uv += [(u0, -z0), (u0 + length, -z0), (u0 + length, -z1), (u0, -z1)]
        order = [0, 1, 2, 0, 2, 3] if flip else [0, 2, 1, 0, 3, 2]
        self.t += [base + i for i in order]
        self.slots += [self.now, self.now]

    def block(self, x, y, z, yaw, long, wide, high):
        """A plain box standing on z, for things that stop people but are drawn by a model."""
        a = math.radians(yaw)
        c, s = math.cos(a), math.sin(a)
        ring = [(x + c * u * long / 2 - s * v * wide / 2, y + s * u * long / 2 + c * v * wide / 2) for u, v in ((-1, -1), (-1, 1), (1, 1), (1, -1))]
        self.box(ring, z, z + high)

    def box(self, ring, z0, z1):
        for p, q in zip(ring, ring[1:] + ring[:1]):
            self.wall(p, q, z0, z1)
        self.flat(Polygon(ring), z1)

    def arrays(self):
        self.slots += [0] * (len(self.t) // 3 - len(self.slots))         # the hills write their triangles themselves
        return (np.array(self.v, np.float32).round(1), np.array(self.uv, np.float32), np.array(self.t, np.int32), np.array(self.slots, np.uint8))

    def save(self, path):
        """The numbers as the editor reads them (UTBSTools::BuildMeshFile), and how to tell whether they changed."""
        v, uv, t, slots = self.arrays()
        if not np.isfinite(v).all():
            raise ValueError(f"bad numbers in {path.stem}")
        data = np.array([len(v), len(slots)], np.int32).tobytes() + v.tobytes() + uv.tobytes() + t.tobytes() + slots.tobytes()
        path.write_bytes(data)
        return {"surfaces": self.surfaces, "collide": self.collide, "hash": hashlib.md5(data).hexdigest()}


# ---------------------------------------------------------------- the city
class City:
    def __init__(self, data, sizes, underground):
        self.data, self.sizes = data, sizes
        self.meshes, self.buildings, self.props, self.blocks = {}, [], defaultdict(list), {}
        self.problems, self.lights, self.sites, self.plain, self.doorless = [], [], [], [], []
        self.left_out = {"under ground": 0, "inside a taller one": 0, "plain blocks": 0}
        found = []
        for s in data["sites"]:
            if s["id"] in underground:
                self.left_out["under ground"] += 1
                continue
            poly = outline(s["rings"])
            if s["id"] == PYRAMID or (not s.get("door") and poly.area < 12 and EXTENT > 1000):
                # Columns, kiosks and the slabs of Berlin's memorial: nobody goes in, so they are solid blocks at their mapped height.
                self.plain.append((s, poly))
                self.left_out["plain blocks"] += 1
                continue
            s["height"] = max(s["height"], 3.2)          # a few are mapped as low as one metre
            found.append((s, poly))
        tree = STRtree([poly for _, poly in found])
        for index, (s, poly) in enumerate(found):
            others = (found[i] + (i,) for i in tree.query(poly.buffer(-0.3), predicate="covered_by") if i != index) if EXTENT > 1000 else ()
            if any(o["height"] > s["height"] or (o["height"] == s["height"] and i < index) for o, _, i in others):
                self.left_out["inside a taller one"] += 1
                continue
            tower = s.get("tower")
            height = s["height"]
            # The upper part gets at least most of a storey.
            split = min(tower["start"] * height / s["floors"], height - 3) if tower else height
            volumes = [(poly, 0, split)]
            if tower:
                volumes.append((outline(tower["rings"]), split, height))
            self.sites.append({"s": s, "volumes": volumes, "poly": poly})
        self.shapes, self.tops = [], []
        for site in self.sites:
            for poly, _, top in site["volumes"]:
                self.shapes.append(poly)
                self.tops.append((top, site["s"]["id"]))
        for s, poly in self.plain:
            self.shapes.append(poly)
            self.tops.append((s["height"], s["id"]))
        self.tree = STRtree(self.shapes)
        self.heights, self.owners = np.array([t for t, _ in self.tops]), np.array([o for _, o in self.tops])
        self.solid = unary_union([p.buffer(0.02) for p in self.shapes])

    def mesh(self, name, material, collide=True):
        return self.meshes.setdefault(name, Mesh(material, collide))

    def span(self, name):
        return round(-self.sizes[name]["min"][1] / 50) / 2

    def neighbour_top(self, x, y, own):
        """How high another building reaches at a spot just outside a wall."""
        hits = self.tree.query(Point(x, y), predicate="within")
        return max((self.tops[i][0] for i in hits if self.tops[i][1] != own), default=0)

    def tops_along(self, e, own, start, step, n, away=0.7):
        """The same for the middles of n stretches of a wall, all at once and remembered."""
        key = (start, step, n)
        known = e.setdefault("tops", {})
        if key not in known:
            along = start + step * (np.arange(n) + 0.5)
            spots = shapely.points(e["p"][0] + e["d"][0] * along + e["out"][0] * away, e["p"][1] + e["d"][1] * along + e["out"][1] * away)
            which, hits = self.tree.query(spots, predicate="within")
            tops = np.zeros(n)
            other = self.owners[hits] != own
            np.maximum.at(tops, which[other], self.heights[hits[other]])
            known[key] = tops.tolist()
        return known[key]

    def block_of(self, s, poly, index):
        """The group that a building streams in with."""
        x0, y0, x1, y1 = poly.bounds
        if max(x1 - x0, y1 - y0) > LARGE or s["id"] in (TOWER, SHOP):
            key, at, box = "b" + s["id"], tuple(s["center"]), [x0, y0, x1, y1]
        else:
            i, j = math.floor((x0 + x1) / 2 / cities.SQUARE), math.floor((y0 + y1) / 2 / cities.SQUARE)
            key, at = f"{i}_{j}", ((i + 0.5) * cities.SQUARE, (j + 0.5) * cities.SQUARE)
            # Slightly inside its square, so it loads with that square alone.
            box = [i * cities.SQUARE + 1, j * cities.SQUARE + 1, (i + 1) * cities.SQUARE - 1, (j + 1) * cities.SQUARE - 1]
        block = self.blocks.setdefault(key, {"key": key, "at": at, "box": box, "top": 0, "sites": [], "sets": {}})
        block["sites"].append(index)
        block["top"] = max(block["top"], KERB + s["height"])
        return block

    # ------------------------------------------------------------ one building
    def floors(self, fam, height, count):
        """Upper floors and how far they stretch, so the walls end exactly at the roof."""
        rest = height - fam.ground
        per = max(1, round(4 / fam.upper)) if fam.upper < 3 else 1
        n = max(count - 1, 0) * per
        if n and 0.8 <= rest / (n * fam.upper) <= 1.2:
            return n, rest / (n * fam.upper), 1
        n = round(rest / fam.upper)
        if n < 1 or (rest < 0.6 * fam.upper and height < 1.55 * fam.ground):
            return 0, 1, height / fam.ground
        return n, rest / (n * fam.upper), 1

    def ring(self, out, e_list, own, z, rise, stretch, names, corner, door=None, offset=0, front=None):
        """One storey of pieces round a ring of edges. Front collects those in front of an open room."""
        high = z + 0.6 * rise
        for i, e in enumerate(e_list):
            before = e_list[i - 1]
            a = 1 if before["square"] else 0
            b = 1 if e["square"] else 0
            inner = e["len"] - a - b
            (px, py), (dx, dy), (ox, oy) = e["p"], e["d"], e["out"]
            span = self.span(names[0])
            if inner < 1.2:
                x, y = px + dx * (a + inner / 2), py + dy * (a + inner / 2)
                if inner > 0.05 and self.tops_along(e, own, a, inner, 1)[0] < high:
                    out["fill"].append((x - ox * 0.1, y - oy * 0.1, z, inner + 0.04, 0.3, rise, e["yaw"]))
            else:
                n = max(1, round(inner / span))
                wide = inner / n
                tops = self.tops_along(e, own, a, wide, n)
                for k in range(n):
                    if tops[k] >= high:
                        continue
                    at = a + k * wide
                    name = names[(k + offset + i) % len(names)]
                    if door and door[0] == i and at <= door[1] < at + wide:
                        name = None
                    seen = door and door[2] is None and door[0] == i and abs(at + wide / 2 - e["len"] / 2) < 3.5 * wide
                    if seen and name and z < 1:
                        name += "_NON"          # clear glass, so the room behind shows
                    if name:
                        (front if seen and front is not None else out["pieces"])[name].append((px + dx * at, py + dy * at, z, e["yaw"], wide / self.span(name), stretch))
                    else:
                        out["gap"] = {"p": (px + dx * at, py + dy * at), "wide": wide, "yaw": e["yaw"], "d": e["d"], "out": e["out"], "z": z}
            if b and corner:
                vx, vy = e["q"]
                f = e_list[(i + 1) % len(e_list)]
                if "corner" not in e:
                    spots = ((vx - dx * 0.5 + ox * 0.7, vy - dy * 0.5 + oy * 0.7),
                             (vx + f["d"][0] * 0.5 + f["out"][0] * 0.7, vy + f["d"][1] * 0.5 + f["out"][1] * 0.7))
                    e["corner"] = min(self.neighbour_top(*s, own) for s in spots)
                if e["corner"] >= high:
                    continue
                back = 0 if self.sizes[corner]["max"][1] > 50 else 1
                out["pieces"][corner].append((vx - dx * back, vy - dy * back, z, e["yaw"], 1, stretch))

    def build(self, site):
        s, name = site["s"], family(site["s"])
        if site["volumes"][0][2] < 0.6 * FAMILIES[name].ground:
            name = "creative"                   # the one with a low ground floor
        elif name == "creative" and 4.45 < site["volumes"][0][2] < 5.6:
            name = "pale"                       # one storey too tall for that
        fam = FAMILIES[name]
        own = s["id"] in (TOWER, SHOP)
        out = {"id": s["id"], "name": title(s), "family": name, "blue": fam.blue, "post": fam.post, "type": s["type"], "turn": math.degrees(s["angle"]),
               "pieces": defaultdict(list), "fill": [], "posts": [], "levels": [], "own": own}
        cx, cy = s["center"]
        out["at"] = (cx, cy)
        block = out["block"] = self.block_of(s, site["poly"], len(self.buildings))
        floors, tower_floor = [], 1000
        for index, (poly, low, top) in enumerate(site["volumes"]):
            rings = [edges(r) for r in (poly.exterior, *poly.interiors)]
            z = KERB + low
            if index == 0:
                n, stretch, first = self.floors(fam, top, max(1, round(s["floors"] * top / s["height"])))
                floors.append(KERB)
            else:
                n, stretch, first = round((top - low) / fam.upper), 0, 0
                stretch = (top - low) / (max(1, n) * fam.upper)
                tower_floor = len(floors)
            per = max(1, round(4 / fam.upper)) if fam.upper < 3 else 1
            above = KERB + low + (fam.ground * first if index == 0 else 0)
            floors += [above + k * fam.upper * stretch for k in range(0, n, per) if (n - k) * fam.upper * stretch > 2.3]
            for r, ring in enumerate(rings):
                z = KERB + low
                if index == 0:
                    door = None
                    if r == 0 and s.get("door"):
                        door = out["door"] = self.door(s, ring, fam, own)
                    base = [fam.base]
                    self.ring(out, ring, s["id"], z, fam.ground * first, first, base, fam.base_corner, door)
                    if door and "gap" in out:
                        self.entry(out, fam.ground * first)
                    z += fam.ground * first
                    if fam.middle and n:
                        self.ring(out, ring, s["id"], z - fam.ground * first / 6, 1, first, [fam.middle[0]], fam.middle[1])
                for k in range(n):
                    row = fam.rows[k % len(fam.rows)]
                    # The panels in front of the lift's office are kept apart, to hide them on the floor in use.
                    front = defaultdict(list) if s["id"] == TOWER and r == 0 else None
                    self.ring(out, ring, s["id"], z, fam.upper * stretch, stretch, row, fam.corner, offset=k,
                              door=(door[0], -1, None) if front is not None else None, front=front)
                    if front is not None:
                        out["levels"].append({"z": z, "pieces": front})
                    z += fam.upper * stretch
                self.ring(out, ring, s["id"], z, 0.3, 1, [fam.trim], fam.trim_corner)
                for i, e in enumerate(ring):
                    if e["turn"] < -4 and not e["square"]:
                        f = ring[(i + 1) % len(ring)]
                        bx, by = e["out"][0] + f["out"][0], e["out"][1] + f["out"][1]
                        size = math.hypot(bx, by) or 1
                        out["posts"].append((e["q"][0] - bx / size * 0.12, e["q"][1] - by / size * 0.12, KERB + low,
                                             0.5, top - low + self.sizes[fam.trim]["max"][2] / 100 - 0.02, math.degrees(math.atan2(by, bx))))
            if abs(z - (KERB + top)) > 0.02:
                self.problems.append(f"{s['id']} {name}: walls end at {z:.2f}, roof at {KERB + top:.2f}")
            self.solid_walls(out, poly, low, top)
            self.far(self.mesh("Far_" + block["key"], "far_glass", False), block["at"], out["family"], poly, low, top)
            self.roof(self.mesh("Roof_" + block["key"], "roof", False), block["at"], s, poly, KERB + top)
            out.setdefault("walls", []).append(self.wall_runs(rings, s["id"]))
        out["floors"], out["tower_floor"], out["roof"] = floors, tower_floor, KERB + s["height"]
        out["core"] = None
        if len(floors) > 1:
            out["core"] = s.get("core") or shaft(s, out, math.cos(s["angle"]), math.sin(s["angle"]))
        self.storeys(out, site)
        self.pack(out, block)
        self.buildings.append(out)
        return out

    def storeys(self, out, site):
        """The floors: what people stand on in every storey, and the shape from which the game lays one when it is wanted."""
        s, block = site["s"], out["block"]
        (cx, cy), (bx, by) = out["at"], block["at"]
        c, n = math.cos(s["angle"]), math.sin(s["angle"])
        hole = None
        if out["core"]:
            x, y = out["core"]
            hole = Polygon([(cx + (x + u) * c - (y + v) * n, cy + (x + u) * n + (y + v) * c) for u, v in ((-SHAFT, -SHAFT), (SHAFT, -SHAFT), (SHAFT, SHAFT), (-SHAFT, SHAFT))])
        walls, out["slabs"] = self.mesh("Walls_" + block["key"], "none"), []
        split = out["tower_floor"]
        for (poly, _, _), levels in zip(site["volumes"], (out["floors"][:split], out["floors"][split:])):
            inside = poly.buffer(-0.1, join_style="mitre")
            inside = inside if inside.area > 1 else poly
            whole, open_ = triangles(inside), triangles(inside.difference(hole)) if hole else None
            pts, idx = open_ or whole
            out["slabs"].append([round(k, 3) for i in idx for k in ((pts[i][0] - cx) * c + (pts[i][1] - cy) * n, -(pts[i][0] - cx) * n + (pts[i][1] - cy) * c)])
            if out["own"]:
                continue
            for z in levels:
                pts, idx = whole if z < 1 else open_ or whole
                here = [(x - bx, y - by) for x, y in pts]
                walls.sheet(here, idx, z + 0.01)
                if z > 1:
                    walls.sheet(here, idx, z + 0.01 - SLAB, True)

    def pack(self, out, block):
        """Move a building's pieces into its block, one set for each model and surface, and check how far they stretch."""
        ox, oy = block["at"]
        index = len(self.buildings)

        def put(mesh, look, kind, numbers):
            if numbers:
                got = block["sets"].setdefault((mesh, look, kind), ([], []))
                got[0].extend(numbers)
                got[1].extend((index, len(numbers) // 7))

        def panels(pieces):
            for name, places in pieces.items():
                if name not in self.sizes:
                    self.problems.append(f"{out['id']}: no piece called {name}")
                for p in places:
                    if not 0.29 <= p[4] <= 1.75 or not 0.55 <= p[5] <= 1.55:
                        self.problems.append(f"{out['id']} {out['family']}: {name} stretched {p[4]:.2f} x {p[5]:.2f}")
                yield name, [round(k, 3) for x, y, z, yaw, wide, tall in places for k in (x - ox, y - oy, z, yaw, 1, wide, tall)]

        for name, numbers in panels(out["pieces"]):
            put(name, "blue" if out["blue"] else "", "Facade", numbers)
        put("cube", out["post"], "Facade", [round(k, 3) for x, y, z, wide, deep, high, yaw in out["fill"] for k in (x - ox, y - oy, z + high / 2, yaw, deep, wide, high)])
        put("cube", out["post"], "None", [round(k, 3) for x, y, z, wide, high, yaw in out["posts"] for k in (x - ox, y - oy, z + high / 2, yaw, wide, wide, high)])
        for kind, surface in (("metal", "metal"), ("pane", "glass")):
            put("cube", surface, "None", [round(k, 3) for x, y, z, deep, across, tall, yaw in out.get("entry", {}).get(kind, ()) for k in (x - ox, y - oy, z + tall / 2, yaw, deep, across, tall)])
        out["fronts"] = [[(name, "blue" if out["blue"] else "", "Facade", numbers) for name, numbers in panels(level["pieces"])] for level in out["levels"]]
        out["count"] = sum(map(len, out["pieces"].values())) + sum(len(p) for level in out["levels"] for p in level["pieces"].values())
        for key in ("pieces", "fill", "posts", "entry"):
            out.pop(key, None)

    def wall_runs(self, rings, own):
        """Each wall as stretches, with how high a neighbour stands against them: no windows below that."""
        runs = []
        for ring in rings:
            for e in ring:
                n = max(1, round(e["len"] / 2))
                step, open_run = e["len"] / n, None
                for k, top in enumerate(self.tops_along(e, own, 0, step, n)):
                    end = (e["p"][0] + e["d"][0] * (k + 1) * step, e["p"][1] + e["d"][1] * (k + 1) * step)
                    if open_run and open_run[2] == top:
                        open_run[1] = end
                    else:
                        open_run = [(e["p"][0] + e["d"][0] * k * step, e["p"][1] + e["d"][1] * k * step), end, top]
                        runs.append(open_run)
        return runs

    def entry(self, out, rise):
        """The surround of a front door: posts, dark side panes, a pane above and a canopy."""
        g = out["gap"]
        wide, (dx, dy), (ox, oy) = g["wide"], g["d"], g["out"]
        mx, my = g["p"][0] + dx * wide / 2, g["p"][1] + dy * wide / 2
        w, high = min(2.4, wide - 0.3), min(2.7, rise - 0.35)
        out["way"] = {"x": mx, "y": my, "ox": ox, "oy": oy, "wide": w, "high": high}
        if out["own"]:
            return
        parts = out["entry"] = {"metal": [], "pane": []}

        def put(kind, along, z, deep, across, tall, forward=0.0):
            if across > 0.02 and tall > 0.02:
                parts[kind].append((mx + dx * along + ox * forward, my + dy * along + oy * forward, KERB + z, deep, across, tall, g["yaw"]))

        spare = (wide - w) / 2 - 0.1
        for side in (-1, 1):
            put("metal", side * (w / 2 + 0.05), 0, 0.22, 0.1, rise)
            put("pane", side * (w / 2 + 0.1 + spare / 2), 0, 0.06, spare, high)
        put("metal", 0, high, 0.24, wide, 0.14)
        put("pane", 0, high + 0.14, 0.06, wide, rise - high - 0.14)
        put("metal", 0, high + 0.02, 1.0, w + 0.7, 0.1, 0.45)

    def door(self, s, ring, fam, opened):
        """The edge and distance along it for the map's own front door, or the nearest wall that can take one."""
        i, t, nx, nz = s["door"]
        r = s["rings"][0]
        (x, y), (u, v) = r[i], r[(i + 1) % len(r)]
        point = Point(x + (u - x) * t, y + (v - y) * t)
        order = sorted(range(len(ring)), key=lambda k: LineString([ring[k]["p"], ring[k]["q"]]).distance(point)
                       + 5 * (1 - ring[k]["out"][0] * nx - ring[k]["out"][1] * nz))
        whole = outline(s["rings"])
        for best in order:
            e = ring[best]
            a = 1 if ring[best - 1]["square"] else 0
            b = 1 if e["square"] else 0
            inner = e["len"] - a - b
            if inner < 1.7:
                continue
            if opened:
                # Doors nearer the middle of the front leave room for the lobby behind them.
                return best, e["len"] / 2, None
            at = (point.x - e["p"][0]) * e["d"][0] + (point.y - e["p"][1]) * e["d"][1]
            wide = inner / max(1, round(inner / self.span(fam.base)))
            spots = sorted((a + (k + 0.5) * wide for k in range(round(inner / wide))), key=lambda c: abs(c - at))
            for c in spots:
                px, py = e["p"][0] + e["d"][0] * c, e["p"][1] + e["d"][1] * c
                if not whole.contains(Point(px - e["out"][0] * 1.2, py - e["out"][1] * 1.2)):
                    continue                # a stub of wall with no room behind it
                if all(self.neighbour_top(px + e["out"][0] * far, py + e["out"][1] * far, s["id"]) < 2.7 for far in (0.7, 1.5)):
                    return best, c, "gap"
        # Rows of garages have fronts too narrow for one.
        self.doorless.append((s["id"], outline(s["rings"]).area))
        return None

    def solid_walls(self, out, poly, low, top):
        """What the player, camera and bullets hit: plain walls and a roof, with a hole where the door is."""
        walls, (cx, cy) = self.mesh("Walls_" + out["block"]["key"], "none"), out["block"]["at"]
        way = out.get("way") if low == 0 else None
        for n, ring in enumerate((poly.exterior, *poly.interiors)):
            for i, e in enumerate(edges(ring)):
                p, q = ((x - cx, y - cy) for x, y in (e["p"], e["q"]))
                if way and n == 0 and i == out["door"][0]:
                    at = (way["x"] - e["p"][0]) * e["d"][0] + (way["y"] - e["p"][1]) * e["d"][1]
                    a, b = ((p[0] + e["d"][0] * s, p[1] + e["d"][1] * s) for s in (at - way["wide"] / 2, at + way["wide"] / 2))
                    walls.wall(p, a, -0.5, KERB + top)
                    walls.wall(b, q, -0.5, KERB + top)
                    walls.wall(a, b, KERB + way["high"], KERB + top)
                else:
                    walls.wall(p, q, low - 0.5, KERB + top)
        walls.flat(shapely.affinity.translate(poly, -cx, -cy), KERB + top)

    # ------------------------------------------------------------ roofs
    def roof(self, mesh, at, s, poly, z):
        """Flat with machines on it, or pitched where the map says so and the shape allows it. Paris gets mansards."""
        here = shapely.affinity.translate(poly, -at[0], -at[1])
        ring = list(here.exterior.coords)[:-1]
        shape = s.get("roof") or ""
        if not s.get("tower") and not here.interiors and len(ring) == 4 and shape in ("gabled", "hipped", "pyramidal") and self.pitched(mesh, ring, shape, z, roof_look(s)):
            return
        if HERE.get("mansards") and not s.get("tower") and shape != "flat" and 11 < s["height"] < 34 and poly.area > 70 and self.mansard(mesh, here, z):
            return
        mesh.on("roof").flat(here, z)
        self.on_roof(s, poly, z)

    def pitched(self, mesh, ring, shape, z, look):
        a, b, c, d = ring
        if math.dist(a, b) < math.dist(b, c):
            a, b, c, d = b, c, d, a
        w, deep = math.dist(a, b), math.dist(b, c)
        if deep < 2 or abs(math.dist(a, c) - math.dist(b, d)) > 0.1 * deep or abs(math.dist(c, d) - w) > 0.1 * w or abs(math.dist(d, a) - deep) > 0.1 * deep:
            return False
        mix = lambda p, q, t: (p[0] + (q[0] - p[0]) * t, p[1] + (q[1] - p[1]) * t)
        left, right = mix(a, d, 0.5), mix(b, c, 0.5)
        inset = 0 if shape == "gabled" else 0.5 if shape == "pyramidal" else min(0.5, deep / (2 * w))
        rise = min(4, deep * 0.27)
        up = lambda p: (*p, z + rise)
        low = lambda p: (*p, z)
        l, r = up(mix(left, right, inset)), up(mix(right, left, inset))
        mesh.on(look)
        middle = np.array([(a[0] + c[0]) / 2, (a[1] + c[1]) / 2, z - 5])
        for face in ((low(a), low(b), r), (low(c), low(d), l), (low(b), low(c), r), (low(d), low(a), l), *(((low(a), r, l), (low(c), l, r)) if inset < 0.5 else ())):
            p, q, o = map(np.array, face)
            normal = np.cross(q - p, o - p)
            if np.linalg.norm(normal) > 0.01:
                mesh.face(*(face if normal @ (p - middle) > 0 else (face[0], face[2], face[1])))
        return True

    def mansard(self, mesh, poly, z):
        """A steep zinc slope all round and a flat top."""
        top = poly.buffer(-1.7, join_style="mitre", mitre_limit=3)
        if top.geom_type != "Polygon" or top.area < 0.3 * poly.area:
            return False
        steep = poly.difference(top)
        mesh.on("zinc")
        edge = shapely.MultiLineString([r.coords for r in (top.exterior, *top.interiors)])
        for part in shapely.get_parts(steep):
            if part.geom_type != "Polygon":
                continue
            pts, idx = triangles(part)
            lift = [z + 3 * (d < 0.02) for d in shapely.distance(shapely.points(pts), edge)]
            for i in range(0, len(idx), 3):
                mesh.face(*((*pts[k], lift[k]) for k in idx[i:i + 3]))
        mesh.on("roof").flat(top, z + 3)
        return True

    def blocks_plain(self):
        """What is too small to be a building."""
        for s, poly in self.plain:
            if s["id"] == PYRAMID:
                ring = list(poly.exterior.coords)[:-1]
                mesh, tip = self.mesh("Pyramid", "far_glass"), (*poly.centroid.coords[0], KERB + s["height"])
                for p, q in zip(ring, ring[1:] + ring[:1]):
                    base = len(mesh.v)
                    mesh.face((*q, KERB), (*p, KERB), tip)
                    mesh.uv[base:] = [(math.dist(p, q), 0), (0, 0), (math.dist(p, q) / 2, -1.2 * s["height"])]
                continue
            mesh = self.mesh("Plain_" + tile_of(*poly.centroid.coords[0]), "concrete")
            ring = list(poly.exterior.coords)[:-1]
            for p, q in zip(ring, ring[1:] + ring[:1]):
                mesh.wall(p, q, 0, KERB + s["height"])
            mesh.flat(poly, KERB + s["height"])

    def on_roof(self, s, poly, z):
        room = poly.buffer(-4)
        if room.is_empty or room.area < 30:
            return
        rng = random.Random(seed(s["id"]))
        x0, y0, x1, y1 = room.bounds
        kinds = ["SM_MM00571_Rooftop_Air_Ventilation_System", "SM_MM00570_Rooftop_Air_Ventilation_System",
                 "SM_MM00520_Rooftop_Air_Ventilation_System", "SM_MM00577_Rooftop_Door_Single"]
        if 12 < s["height"] < 32 and HERE.get("tanks"):
            kinds.append("SM_MM00576_Rooftop_Water_Tank")
        placed = []
        for _ in range(40):
            if len(placed) >= min(5, 1 + room.area // 250):
                break
            p = Point(rng.uniform(x0, x1), rng.uniform(y0, y1))
            if room.contains(p) and all(p.distance(q) > 7 for q in placed):
                placed.append(p)
                self.props[kinds[len(placed) % len(kinds)]].append((p.x, p.y, z, math.degrees(-s["angle"]) + 90 * rng.randrange(4), 1))

    # ------------------------------------------------------------ the skyline
    def far(self, walls, at, fam, poly, low, top):
        """The same building from a distance: walls with a window pattern."""
        walls.on("far_" + {"blue": "glass", "grid": "glass", "green": "green", "creative": "green", "brick": "brick", "stone": "stone", "civic": "stone"}.get(fam, "pale"))
        for ring in (poly.exterior, *poly.interiors):
            along = 0
            for e in edges(ring):
                p, q = ((x - at[0], y - at[1]) for x, y in (e["p"], e["q"]))
                walls.wall(p, q, KERB + low, KERB + top, along)
                along += e["len"]

    def stand(self, index):
        """A building's distant twin on its own, for what lies beyond the edge."""
        b, site = self.buildings[index], self.sites[index]
        name = "Stand_" + b["id"]
        if name not in self.meshes:
            mesh = self.mesh(name, "far_glass", False)
            for poly, low, top in site["volumes"]:
                self.far(mesh, b["at"], b["family"], poly, low, top)
                mesh.on("roof").flat(shapely.affinity.translate(poly, -b["at"][0], -b["at"][1]), KERB + top)
        return b["id"]

    # ------------------------------------------------------------ streets
    def streets(self):
        roads = [r for r in self.data["roads"]]
        disc, mapped = shapely.box(-EDGE, -EDGE, EDGE, EDGE), shapely.box(-EXTENT, -EXTENT, EXTENT, EXTENT)
        water = unary_union([outline(r) for r in self.data["water"]])
        self.sea = sea(CITY, water)
        strips = []
        for width, path, name, oneway, kind in roads:
            half = width / 2 + (PARKING if kind != "service" else 0)
            strips.append(LineString(path).buffer(half, cap_style="round", join_style="round", quad_segs=6))
        strips += [line.buffer(width / 2 + 2) for width, line in continued(roads)] + [rim(self.sea)]
        lots = unary_union([p.buffer(1.6, join_style="mitre") for p in self.shapes])
        road = unary_union(strips).difference(lots).intersection(disc).buffer(-0.4).buffer(0.4).simplify(0.05)
        self.road = road
        parks = unary_union([outline(rings) for _, rings in self.data["parks"]]).difference(road)
        water = unary_union([water, self.sea.intersection(disc).difference(mapped)]).difference(self.solid.buffer(3))
        if HERE.get("plaza"):
            plaza = next(outline(rings) for name, rings in self.data["parks"] if name == HERE["plaza"]).difference(road)
        else:
            # The paved ground round the start, in the plaza's own stone.
            near = max(shapely.get_parts(Point(START).buffer(46).difference(unary_union([road.buffer(3), parks, water, self.solid]))), key=lambda g: g.area)
            plaza = near.buffer(-1.5).buffer(1.5) if near.distance(Point(START)) < 1 and near.area > 900 else Polygon()
        self.water = water
        land = disc.difference(road).difference(water)
        paved = land.difference(parks)
        green = parks.difference(plaza.buffer(0.1)).difference(water).difference(self.solid)
        self.plaza, self.green = plaza, green
        self.land = land
        # Where the map has nothing to say, just inside the edge of the near ground.
        self.blank = paved.difference(mapped).difference(self.solid.buffer(6))
        for name, area, z, material in (("Road", road, 0, "asphalt"), ("Walk", paved, KERB, "pavement"), ("Green", green, KERB, "grass"), ("Water", water, -0.6, "water")):
            if not plaza.is_empty and name == "Walk":
                area = area.difference(plaza)
            for (i, j), piece in quarters(area, TILE).items():
                if piece.area > 0.5:
                    self.mesh(f"{name}_{i}_{j}", material).flat(piece, z)
        if not plaza.is_empty:
            self.mesh("Plaza", "plaza").flat(plaza, KERB)
        # A wall down to the water wherever it meets land or a bridge.
        for poly in shapely.get_parts(shapely.orient_polygons(water, exterior_cw=True)):
            for ring in (poly.exterior, *poly.interiors):
                pts = list(ring.coords)
                for p, q in zip(pts, pts[1:]):
                    if max(map(abs, p)) < EDGE - 1:
                        self.mesh("Quay_" + tile_of(*p), "concrete", False).wall(p, q, -1, KERB - 0.005, flip=True)
        # Unseen walls round the water, from both sides. Only someone who walks on water gets past.
        for poly in shapely.get_parts(water.simplify(0.4)):
            if poly.geom_type != "Polygon":
                continue
            for ring in (poly.exterior, *poly.interiors):
                pts = list(ring.coords)
                for p, q in zip(pts, pts[1:]):
                    if max(map(abs, p)) < EDGE - 1 and math.dist(p, q) > 0.05:
                        for a, b in ((p, q), (q, p)):
                            self.mesh("Shore", "none").wall(a, b, -1, 4)
        for poly in shapely.get_parts(shapely.orient_polygons(road.buffer(0), exterior_cw=True)):
            for ring in (poly.exterior, *poly.interiors):
                pts = list(ring.coords)
                for p, q in zip(pts, pts[1:]):
                    if max(map(abs, p)) < EDGE - 1:
                        self.mesh("Kerbs_" + tile_of(*p), "kerb").wall(p, q, -0.1, KERB, flip=True)
        # A stone edge along the top of each kerb, so pavement and road read apart from a distance.
        edge = road.buffer(0.16, join_style="mitre").difference(road.buffer(0.001)).intersection(land)
        self.tiled("KerbTops", "kerb", edge, KERB + 0.006)
        self.cells = quarters(road, 100)
        self.markings(roads)
        self.dress(roads)

    def tiled(self, name, material, area, z):
        """Something flat, cut up so each ground tile holds its own share."""
        for part in shapely.get_parts(area):
            if part.geom_type != "Polygon" or part.is_empty:
                continue
            x0, y0, x1, y1 = part.bounds
            i, j = math.floor(x0 / TILE), math.floor(y0 / TILE)
            whole = x1 <= (i + 1) * TILE and y1 <= (j + 1) * TILE
            for (i, j), piece in ({(i, j): part} if whole else quarters(part, TILE)).items():
                if piece.area > 0.02:
                    self.mesh(f"{name}_{i}_{j}", material, False).flat(piece, z)

    def junctions(self, roads):
        ends = defaultdict(set)
        for n, (width, path, name, oneway, kind) in enumerate(roads):
            if kind != "service":
                for p in path:
                    ends[tuple(p)].add(name or n)
        return [p for p, names in ends.items() if len(names) > 1]

    def markings(self, roads):
        shapely.prepare(self.road)

        def paint(area, z=0.012, kind="Paint"):
            self.tiled(kind, "white" if kind == "Paint" else "yellow", area, z)

        def on_road(area):
            # Cutting against the whole city's road is slow, and most paint lies well inside it.
            if self.road.contains(area):
                return area
            x0, y0, x1, y1 = (math.floor(k / 100) for k in area.bounds)
            return unary_union([area.intersection(self.cells[i, j]) for i in range(x0, x1 + 1) for j in range(y0, y1 + 1) if (i, j) in self.cells])

        nodes = self.junctions(roads)
        clear = unary_union([Point(p).buffer(12) for p in nodes])
        shapely.prepare(clear)
        for width, path, name, oneway, kind in roads:
            if width < 6 or kind == "service":
                continue
            line = LineString(path).difference(clear)
            for part in shapely.get_parts(line):
                if part.geom_type != "LineString" or part.length < 6:
                    continue
                lanes = max(2, round(width / 3.1))
                for k in range(1, lanes):
                    curve = part.offset_curve(k * width / lanes - width / 2) if abs(k * width / lanes - width / 2) > 0.05 else part
                    if curve.is_empty:
                        continue
                    if not oneway and k == lanes // 2:
                        paint(curve.buffer(0.1, cap_style="flat"), kind="PaintYellow")
                        continue
                    # A sharp bend can break the line beside it in two.
                    for side in shapely.get_parts(curve):
                        at = 0
                        while at + 3 < side.length:
                            paint(shapely.ops.substring(side, at, at + 3).buffer(0.08, cap_style="flat"))
                            at += 9
                for sign in (-1, 1):
                    side = part.offset_curve(sign * (width / 2 + 0.05))
                    if not side.is_empty:
                        paint(on_road(side.buffer(0.05, cap_style="flat")))
        # Crossings where the map has signals, one across each street that meets there.
        self.corners = []
        wide = [(LineString(path), width) for width, path, name, oneway, kind in roads if kind != "service" and width >= 6]
        ways = STRtree([line for line, _ in wide])
        for sx, sy in self.data["signals"]:
            for hit in ways.query(Point(sx, sy).buffer(1), predicate="intersects"):
                line, width = wide[hit]
                at = line.project(Point(sx, sy))
                for way in (-1, 1):
                    spot = at + way * 10
                    if not 0 < spot < line.length:
                        continue
                    a, b = line.interpolate(spot), line.interpolate(spot + 0.1 * way)
                    d = ((b.x - a.x) * 10, (b.y - a.y) * 10)
                    size = math.hypot(*d) or 1
                    d = (d[0] / size, d[1] / size)
                    half = width / 2 + PARKING
                    k = -half + 0.5
                    while k < half:
                        cx, cy = a.x - d[1] * k, a.y + d[0] * k
                        bar = LineString([(cx - d[0] * 1.5, cy - d[1] * 1.5), (cx + d[0] * 1.5, cy + d[1] * 1.5)])
                        paint(on_road(bar.buffer(0.22, cap_style="flat")), 0.013)
                        k += 0.95
                    self.corners.append((a.x + d[0] * 2.2 - d[1] * (half + 0.7), a.y + d[1] * 2.2 + d[0] * (half + 0.7),
                                         math.degrees(math.atan2(d[1], d[0])) - 90))

    def dress(self, roads):
        rng = random.Random(7)
        kerbs = self.road.buffer(0.3)
        for shape in (kerbs, self.land, self.solid):
            shapely.prepare(shape)
        nodes = [Point(p) for p in self.junctions(roads)]
        near_nodes = STRtree(nodes)
        doors = STRtree([Point(b["way"]["x"] + 2 * b["way"]["ox"], b["way"]["y"] + 2 * b["way"]["oy"]) for b in self.buildings if "way" in b])
        taken = defaultdict(list)
        # The first contract is fought here, so nothing stands in the line of sight.
        opening = shapely.box(START[0] - 9, START[1] - 30, START[0] + 9, START[1] + 8) if EXTENT > 1000 else Polygon()
        shapely.prepare(opening)

        def take(x, y):
            taken[x // 10, y // 10].append((x, y))

        def free(x, y, gap, wall):
            p = Point(x, y)
            around = (t for i in (-1, 0, 1) for j in (-1, 0, 1) for t in taken.get((x // 10 + i, y // 10 + j), ()))
            return (self.land.contains(p) and p.distance(nodes[near_nodes.nearest(p)]) > 13 and all(math.dist((x, y), t) > gap for t in around)
                    and not len(self.tree.query(p, predicate="dwithin", distance=wall)) and not len(doors.query(p, predicate="dwithin", distance=4))
                    and p.distance(Point(START)) > 5 and not opening.contains(p))

        for width, path, name, oneway, kind in roads:
            line = LineString(path)
            if kind == "service" or width < 6:
                continue
            half = width / 2 + PARKING
            for side in (-1, 1):
                at = rng.uniform(4, 9)
                n = 0
                while at < line.length:
                    a, b = line.interpolate(at), line.interpolate(min(line.length, at + 0.5))
                    c = line.interpolate(max(0, at - 0.5))
                    d = (b.x - c.x, b.y - c.y)
                    size = math.hypot(*d) or 1
                    d = (d[0] / size, d[1] / size)
                    yaw = math.degrees(math.atan2(d[1], d[0]))
                    x, y = a.x - d[1] * side * (half + 0.95), a.y + d[0] * side * (half + 0.95)
                    if free(x, y, 7, 2.6):
                        take(x, y)
                        n += 1
                        if n % 3 == 0:
                            self.props["lamp"].append((x, y, KERB, yaw - 90 * side, 1))
                        else:
                            self.props["tree"].append((x, y, KERB, rng.uniform(0, 360), rng.uniform(0.85, 1.1)))
                    at += 9
                at = rng.uniform(7, 12)
                while at < line.length - 7:
                    a, b = line.interpolate(at), line.interpolate(at + 0.5)
                    d = ((b.x - a.x) * 2, (b.y - a.y) * 2)
                    x, y = a.x - d[1] * side * (half - 1.15), a.y + d[0] * side * (half - 1.15)
                    p = Point(x, y)
                    if (rng.random() < 0.42 and p.distance(nodes[near_nodes.nearest(p)]) > 17
                            and kerbs.contains(LineString([(x - d[0] * 2.4, y - d[1] * 2.4), (x + d[0] * 2.4, y + d[1] * 2.4)]))):
                        away = 0 if oneway or side == 1 else 180
                        self.props["car"].append((x, y, 0.01, math.degrees(math.atan2(d[1], d[0])) + away, 1))
                    at += rng.uniform(5.8, 8)
        for x, y, yaw in self.corners:
            if self.land.contains(Point(x, y)) and not len(self.tree.query(Point(x, y), predicate="dwithin", distance=0.6)):
                self.props["signal"].append((x, y, KERB, yaw, 1))
        # The planters and benches of the browser game's Westlake Park.
        for x, y in () if CITY != "seattle" else ((-19, -18), (-13, -9), (-9, -1), (9, -23), (10, -11), (11, 2), (9, 22), (12, 36)):
            if self.plaza.buffer(-1).contains(Point(x, y)):
                self.props["planter"].append((x, y, KERB, 59, 1))
                self.props["tree"].append((x, y, KERB + 0.35, rng.uniform(0, 360), 0.8))
                side = -1 if x > 0 else 1
                self.props["bench"].append((x + side * 2.1, y, KERB, 0 if side > 0 else 180, 1))
        for x, y in self.data["trees"]:
            if free(x, y, 5, 2.6):
                take(x, y)
                self.props["tree"].append((x, y, KERB, rng.uniform(0, 360), 1))
        # The map of these cities marks the trees along streets, but few in the big parks.
        for poly in shapely.get_parts(self.green) if HERE.get("woods") else ():
            if poly.area < 4000 or poly.length ** 2 / poly.area > 400:
                continue
            x0, y0, x1, y1 = poly.bounds
            shapely.prepare(poly)
            for _ in range(int((x1 - x0) * (y1 - y0) / HERE["woods"])):
                x, y = rng.uniform(x0, x1), rng.uniform(y0, y1)
                if poly.contains(Point(x, y)) and math.dist((x, y), START) > 45 and free(x, y, 7, 4):
                    take(x, y)
                    self.props["tree"].append((x, y, KERB, rng.uniform(0, 360), rng.uniform(0.8, 1.15)))


BLOCKS = {"car": (4.7, 1.95, 1.45), "tree": (0.45, 0.45, 5), "lamp": (0.3, 0.3, 6), "signal": (0.4, 0.4, 6), "planter": (1.35, 1.35, 0.7), "bench": (0.8, 2.1, 0.5)}


def radar(city):
    """Road lines and parks near the start, and a straight stretch of avenue to measure on."""
    lines = []
    for width, path, name, oneway, kind in city.data["roads"]:
        for p, q in zip(path, path[1:]):
            lines.append([*p, *q, width + (2 * PARKING if kind != "service" else 0)])
    parks = []
    for name, rings in city.data["parks"]:
        points, index = triangles(outline(rings))
        parks += [points[i] for i in index]
    # In pieces of 50 m, because the round radar leaves out whatever has no corner inside it.
    first_water, cell = len(parks), 50
    x0, y0, x1, y1 = city.water.bounds if not city.water.is_empty else (0, 0, 0, 0)
    reach = HERE["half"] + 400
    cells = [shapely.box(x, y, x + cell, y + cell) for x in range(max(-reach, int(x0 // cell) * cell), min(reach, int(x1) + 1), cell)
             for y in range(max(-reach, int(y0 // cell) * cell), min(reach, int(y1) + 1), cell)]
    shapely.prepare(city.water)
    for piece in cells:
        for poly in shapely.get_parts(city.water.intersection(piece)) if city.water.intersects(piece) else ():
            if poly.geom_type == "Polygon" and poly.area > 1:
                points, index = triangles(poly)
                parks += [points[i] for i in index]
    wide = [line for line in lines if line[4] > 12]
    for reach in (45, 150, 400, 1200):
        near = [line for line in wide if LineString([line[:2], line[2:4]]).distance(Point(START)) < reach and math.dist(line[:2], line[2:4]) > 60]
        if near:
            break
    best = max(near or wide, key=lambda line: math.dist(line[:2], line[2:4]))
    return {"lines": lines, "parks": parks, "first_water": first_water, "avenue": best}


def doorway_clear(city, room):
    """Whether a person can pass the wall at a door that opens."""
    (ax, ay), a = room["at"], math.radians(room["yaw"])
    out = (math.cos(a), math.sin(a))
    walls = city.meshes["Walls_b" + room["id"]]
    cx, cy = next(b["at"] for b in city.buildings if b["id"] == room["id"])
    for z in (0.6, 1.2, 2.2):
        for side in (-0.8, 0, 0.8):
            p = [(ax - cx + out[0] - out[1] * side) * 100, (ay - cy + out[1] + out[0] * side) * 100, z * 100]
            for i in range(0, len(walls.t), 3):
                q, r, s = (walls.v[k] for k in walls.t[i:i + 3])
                if min(abs(q[0] - p[0]), abs(r[0] - p[0]), abs(s[0] - p[0])) > 9000:
                    continue
                # Where a level line two metres long, straight through the door, meets the triangle.
                e1, e2 = [r[k] - q[k] for k in range(3)], [s[k] - q[k] for k in range(3)]
                d = (-out[0] * 200, -out[1] * 200, 0)
                h = (d[1] * e2[2] - d[2] * e2[1], d[2] * e2[0] - d[0] * e2[2], d[0] * e2[1] - d[1] * e2[0])
                det = sum(x * y for x, y in zip(e1, h))
                if abs(det) < 1e-6:
                    continue
                t0 = [p[k] - q[k] for k in range(3)]
                u = sum(x * y for x, y in zip(t0, h)) / det
                c = (t0[1] * e1[2] - t0[2] * e1[1], t0[2] * e1[0] - t0[0] * e1[2], t0[0] * e1[1] - t0[1] * e1[0])
                v, t = sum(x * y for x, y in zip(d, c)) / det, sum(x * y for x, y in zip(e2, c)) / det
                if u >= 0 and v >= 0 and u + v <= 1 and 0 <= t <= 1:
                    return False
    return True


def check(city):
    """Every wall storey must be covered end to end, by a piece, a filler, a corner or a neighbour, and she must have room to start."""
    problems = list(city.problems)
    for name, m in city.meshes.items():
        if not m.t:
            problems.append(f"empty mesh {name}")
    large = [name for name, area in city.doorless if area > 40]
    if len(large) > 0.004 * len(city.buildings):
        problems.append(f"{len(large)} large buildings have no wall for their door: {large[:5]}")
    # Where she and the first contract's enemies stand, and the ground between them.
    field = shapely.box(START[0] - 5, START[1] - 26, START[0] + 5, START[1] + 3)
    if city.solid.intersects(field) and CITY != "seattle":
        problems.append("a building stands in the first fight")
    if not city.land.contains(Point(START)) or city.solid.distance(Point(START)) < 1.5:
        problems.append("the start is not on free ground")
    return problems


def sites(city):
    """What the game needs to know to furnish a building when someone comes near."""
    rows = []
    for b, site in zip(city.buildings, city.sites):
        s = site["s"]
        tower = s.get("tower") or {}
        core = b["core"]
        point = lambda p: {"x": p[0], "y": p[1]}
        walls = [[{"p": point(p), "q": point(q), "top": top} for p, q, top in runs] for runs in b["walls"]]
        rows.append({
            "id": b["id"], "title": b["name"], "type": s["type"], "seed": seed(b["id"]) & 0x7fffffff, "at": point(s["center"]), "angle": math.degrees(s["angle"]),
            "floors": [round(z, 3) for z in b["floors"]], "roof": b["roof"], "towerFloor": b["tower_floor"], "walls": walls[0], "towerWalls": walls[1] if len(walls) > 1 else [],
            "bLift": bool(core) and len(b["floors"]) > 1, "lift": point(core or (0, 0)), "bOwn": b["own"],
            "rooms": [{"x": x, "y": y, "z": side} for x, y, side in s.get("rooms") or []], "towerRooms": [{"x": x, "y": y, "z": side} for x, y, side in tower.get("rooms") or []],
            "slab": b["slabs"][0], "towerSlab": b["slabs"][1] if len(b["slabs"]) > 1 else [],
            "fixtures": [point(p) for p in s.get("fixtures") or []], "towerFixtures": [point(p) for p in tower.get("fixtures") or []],
            "ways": [{"at": point((b["way"]["x"], b["way"]["y"])), "out": point((b["way"]["ox"], b["way"]["oy"])), "wide": b["way"]["wide"], "high": b["way"]["high"]}] if "way" in b else []})
    return rows


def moving(city):
    """What walks and drives: pavements a little in from the kerb, the map's routes and the traffic lights. Centimetres."""
    point = lambda p: {"x": round(p[0] * 100, 1), "y": round(p[1] * 100, 1)}
    inside = shapely.box(-EXTENT + 4, -EXTENT + 4, EXTENT - 4, EXTENT - 4)
    walks = []
    # Round the start as well, where there is no plaza to follow.
    round_start = [city.plaza.buffer(-5), city.plaza.buffer(-11)] if not city.plaza.is_empty else [Point(START).buffer(r).intersection(city.land) for r in (18, 27)]
    # Along every kerb, and twice round the inside of the plaza, where the game begins.
    for area in (city.land.buffer(-2.4), *round_start):
        for ring in (r for poly in shapely.get_parts(area) if not poly.is_empty for r in (poly.exterior, *poly.interiors)):
            line = LineString(ring.simplify(0.3).coords).intersection(inside)
            line = line.difference(unary_union([city.shapes[i].buffer(0.72) for i in city.tree.query(line, predicate="dwithin", distance=0.72)]))
            parts = [p for p in shapely.get_parts(line) if p.geom_type == "LineString"]
            merged = shapely.line_merge(shapely.MultiLineString(parts)) if len(parts) > 1 else parts[0] if parts else None
            for part in shapely.get_parts(merged) if merged is not None else ():
                if part.length < 40:
                    continue
                loop = math.dist(part.coords[0], part.coords[-1]) < 0.1
                walks.append({"points": [point(p) for p in (part.coords[:-1] if loop else part.coords)], "bLoop": loop})
    real = [(LineString(path), width) for width, path, name, oneway, kind in city.data["roads"] if kind != "service"]
    nearest = STRtree([line for line, _ in real])
    routes = []
    for path, oneway in city.data["routes"]:
        line = LineString(path)
        middles = [line.interpolate(k, normalized=True) for k in (0.2, 0.35, 0.5, 0.65, 0.8)]
        widths = sorted(real[nearest.nearest(m)][1] for m in middles)
        routes.append({"points": [point(p) for p in path], "bOneWay": bool(oneway), "width": round(widths[1] * 100)})
    return {"walks": walks, "routes": routes, "junctions": [point(p) for p in city.data["signals"]], "stop": 1400,
            "poles": [{"at": {**point((x, y)), "z": z * 100}, "yaw": round(yaw, 2)} for x, y, z, yaw, _ in city.props["signal"]]}


# Where a lift may go, the nearest to the middle first, and the room it needs.
TRIES = np.array(sorted(((x / 2, y / 2) for x in range(-40, 41) for y in range(-40, 41)), key=lambda p: math.hypot(*p)))
NEEDS = np.array(((-1.75, -3.2), (1.75, -3.2), (1.75, 1.75), (-1.75, 1.75), (-1.75, -3.2)))


def shaft(s, b, c, n):
    """Room for a lift in a small building the map gives none: clear of the walls and the door."""
    poly = outline((s.get("tower") or s)["rings"]).buffer(-0.3)
    if poly.is_empty:
        return None
    cx, cy = s["center"]
    x0, y0, x1, y1 = poly.bounds
    way = b.get("way")
    turn = np.array(((c, n), (-n, c)))
    middles = TRIES @ turn + (cx, cy)
    near = TRIES[(middles[:, 0] > x0) & (middles[:, 0] < x1) & (middles[:, 1] > y0) & (middles[:, 1] < y1)]
    shapely.prepare(poly)
    for at in range(0, len(near), 400):
        some = near[at:at + 400]
        boxes = shapely.polygons((some[:, None, :] + NEEDS) @ turn + (cx, cy))
        fits = shapely.contains(poly, boxes)
        if way:
            fits &= shapely.distance(boxes, Point(way["x"], way["y"])) > 1.6
        if fits.any():
            return tuple(some[fits.argmax()].tolist())
    return None


def main():
    clock = time.time()

    def stamp(what):
        nonlocal clock
        print(f"  {what}: {time.time() - clock:.1f} s", flush=True)
        clock = time.time()

    data = json.loads(MAP.read_text(encoding="utf8"))
    extra = MAP.with_name("extra.json")
    extra = json.loads(extra.read_text()) if extra.exists() else {}
    data["water"] = data["water"] + extra.get("water", [])
    # A complex mapped as one thing can stand as two buildings. Each needs an id of its own.
    seen = {}
    for s in data["sites"]:
        seen[s["id"]] = seen.get(s["id"], 0) + 1
        if seen[s["id"]] > 1:
            s["id"] += "bcdefghijklmnopqrstuvwxyz"[seen[s["id"]] - 2]
    sizes = json.loads((repo / "Saved/kit_bounds.json").read_text())
    city = City(data, sizes, set(extra.get("underground", ())))
    stamp("reading")
    for site in city.sites:
        city.build(site)
    city.blocks_plain()
    stamp("buildings")
    city.streets()
    stamp("streets")
    beyond = outskirts(city.mesh, [site["poly"] for site in city.sites], city.buildings, data["roads"], city.blank, KERB, city.sea)
    ids = {b["id"]: i for i, b in enumerate(city.buildings)}
    for pick in sorted({row[0] for row in beyond}):
        city.stand(ids[pick])
    stands = seeds_horizon(city) if CITY == "seattle" else {}
    for kind, (long, wide, high) in BLOCKS.items():
        for x, y, z, yaw, _ in city.props[kind]:
            city.mesh("Block_" + tile_of(x, y), "none").block(x, y, z, yaw, long, wide, high)
    stamp("beyond the edge")
    opened = rooms(city, KERB + 0.02, TOWER, SHOP) if CITY == "seattle" else {}
    places = sites(city)
    streets = moving(city)
    problems = check(city)
    problems += [f"the door of the {name} is walled up" for name in opened if not doorway_clear(city, opened[name])]
    doors = sum(bool(s["ways"]) for s in places)
    if doors + len(city.doorless) != sum(bool(site["s"].get("door")) for site in city.sites):
        problems.append(f"only {doors} doors")
    stamp("checks")
    if opened:
        # Every city uses the same door leaves and lift cabin.
        (repo / "Saved/leaves.json").write_text(json.dumps({"leaf": opened["shop"]["leaf"], "lift_leaf": opened["tower"]["lift_leaf"], "cabin": opened["tower"]["cabin"]}))
    path = cities.folder(CITY)
    for part in ("meshes", "blocks"):
        (path / part).mkdir(parents=True, exist_ok=True)
    index = {name: mesh.save(path / "meshes" / (name + ".bin")) for name, mesh in city.meshes.items()}
    for key, block in city.blocks.items():
        sets = [[*what, numbers, shares] for what, (numbers, shares) in sorted(block["sets"].items())]
        (path / "blocks" / (key + ".json")).write_text(json.dumps(sets))
    plan = [{k: b[k] for k in ("id", "name", "family", "at", "roof", "turn", "own")} | {"walls": [[p, q] for runs in b["walls"][:1] for p, q, _ in runs], "fronts": b["fronts"], "block": b["block"]["key"]} for b in city.buildings]
    out = {"start": START, "buildings": plan, "blocks": [{k: block[k] for k in ("key", "at", "box", "top", "sites")} for block in city.blocks.values()], "meshes": index,
           "props": city.props, "rooms": opened, "beyond": beyond, "stands": stands, **radar(city)}
    (path / "layout.json").write_text(json.dumps(out))
    (path / "sites.json").write_text(json.dumps(places))
    (path / "streets.json").write_text(json.dumps(streets))
    stamp("writing")
    print(f"{len(streets['walks'])} walks, {len(streets['routes'])} routes, {len(streets['junctions'])} junctions, {len(streets['poles'])} traffic lights")
    print(f"{len(data['sites'])} mapped buildings, {len(city.buildings)} built in {len(city.blocks)} blocks with {sum(b['count'] for b in city.buildings):,} pieces; left out: {city.left_out}")
    print(f"{doors} doors, {len(city.doorless)} without a wall for one, {sum(len(s['floors']) for s in places):,} floors, "
          f"{sum(s['bLift'] for s in places)} lifts, {sum(len(s['floors']) > 1 and not s['bLift'] for s in places)} taller buildings without one")
    print(f"{len(city.meshes)} meshes with {sum(len(m.t) for m in city.meshes.values()) // 3:,} triangles")
    print({k: len(v) for k, v in city.props.items()}, f"{sum(f.stat().st_size for f in path.rglob('*') if f.is_file()) / 2**20:.0f} MB")
    for p in problems[:25]:
        print("problem:", p)
    print(f"{CITY}: {len(problems)} problems")
    return bool(problems)


def seeds_horizon(city):
    """The twins that stand on the horizon of the seeded cities: towers, and low buildings square to the compass that fit a quarter of a block."""
    order = sorted(range(len(city.buildings)), key=lambda i: city.buildings[i]["id"])
    tall = [i for i in order if city.buildings[i]["roof"] > 45 and not city.buildings[i]["own"]]
    low = []
    for i in order:
        b, (cx, cy) = city.buildings[i], city.buildings[i]["at"]
        x0, y0, x1, y1 = city.sites[i]["poly"].bounds
        reach, off = max(cx - x0, x1 - cx, cy - y0, y1 - cy), b["turn"] % 90
        if 6 < b["roof"] < 30 and 8 < reach < 17.5 and min(off, 90 - off) < 4:
            low.append(i)
    return {"tall": [city.stand(i) for i in tall[::max(1, len(tall) // 24)]], "low": [city.stand(i) for i in low[::max(1, len(low) // 40)]]}


if __name__ == "__main__":
    sys.exit(main())
