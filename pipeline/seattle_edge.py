"""What lies beyond the mapped square of Seattle: streets that carry on, plain distant blocks, the bay and hills.

Nobody can walk here. The buildings are the stand-ins of real ones, so they cost no new meshes.
seattle_layout.py calls this. Units are metres, and Y points south.
"""
import math
import random

try:
    import shapely
    from shapely import LineString, Point, Polygon
    from shapely.affinity import rotate, translate
    from shapely.ops import unary_union
except ImportError:          # the editor's own Python, which only wants the hills
    shapely = None

HALF, GROUND, TOWN, FAR = 1000, 1200, 2700, 9000     # mapped half-width, near ground, last buildings, last hills
STEP = 118                                           # between the streets that cross
# Elliott Bay leaves the map through its south-west corner.
SHORE = [(-1000, -23), (-1240, -230), (-1700, -560), (-2500, -980), (-3800, -1500), (-FAR, -2300)]
SOUTH = [(-FAR, FAR), (-700, FAR), (-560, 4200), (-420, 2300), (-300, 1500), (-214, 1000)]
SEA = Polygon(SHORE + SOUTH + [(-600, 600)]) if shapely else None


def continued(roads):
    """The streets that reach the edge of the map, carried on: first the way they were going, then straight out."""
    ends = []
    for width, path, name, oneway, kind in roads:
        if kind == "service" or width < 6 or len(path) < 2:
            continue
        for p, q in ((path[1], path[0]), (path[-2], path[-1])):
            axis = 0 if abs(q[0]) >= abs(q[1]) else 1
            if abs(q[axis]) < HALF - 1:
                continue
            long = math.dist(p, q) or 1
            d = ((q[0] - p[0]) / long, (q[1] - p[1]) / long)
            side = math.copysign(1, q[axis])
            if d[axis] * side > 0.5:
                ends.append((axis, side, q[1 - axis], width, q, d))
    lines, last = [], {}
    for axis, side, along, width, q, d in sorted(ends):
        if along - last.get((axis, side), -1e9) < 48:
            continue
        last[axis, side] = along
        run = (GROUND + 30 - abs(q[axis])) / abs(d[axis])
        a = (q[0] + d[0] * run, q[1] + d[1] * run)
        b = (side * TOWN, a[1]) if axis == 0 else (a[0], side * TOWN)
        lines.append((max(width, 9), LineString([(q[0] - d[0], q[1] - d[1]), a, b])))
    return lines


def rim():
    """One street all the way round, just past the edge of the map."""
    r = HALF + 105
    return LineString([(-r, -r), (r, -r), (r, r), (-r, r), (-r, -r)]).buffer(6.5, join_style="mitre").difference(SEA.buffer(12))


def noise(x, y):
    return (math.sin(x * 0.0011 + 1.3) * math.cos(y * 0.0014 - 0.4) + 0.5 * math.sin(x * 0.0031 - y * 0.0023) + 0.25 * math.sin(x * 0.007 + y * 0.006)) / 1.75


def hills(mesh, sea=None):
    """A ring of land that rises behind the last buildings, and across the water."""
    rings, spokes = [2500, 2900, 3300, 3800, 4400, 5100, 5900, 6800, 7800, FAR], 160
    if sea:
        sea = sea.buffer(150)
        shapely.prepare(sea)
    rows = []
    for r in rings:
        row = []
        for k in range(spokes):
            a = math.tau * k / spokes
            x, y = r * math.cos(a), r * math.sin(a)
            near = 5600 if sea and sea.contains(Point(x, y)) else 2700
            rise = min(1, max(0, (r - near) / 2300))
            rise = rise * rise * (3 - 2 * rise)
            row.append((x, y, -3 + rise * (150 + 110 * noise(x, y)) + 330 * max(0, (r - 5200) / (FAR - 5200)) ** 1.4))
        rows.append(row)
    for i in range(len(rings) - 1):
        for k in range(spokes):
            j = (k + 1) % spokes
            a, b, c, d = rows[i][k], rows[i + 1][k], rows[i + 1][j], rows[i][j]
            base = len(mesh.v)
            mesh.v += [(x * 100, y * 100, z * 100) for x, y, z in (a, b, c, d)]
            mesh.uv += [(x, y) for x, y, _ in (a, b, c, d)]
            mesh.t += [base, base + 1, base + 2, base, base + 2, base + 3]


def outskirts(mesh, shapes, buildings, roads, blank, kerb):
    """Adds the ground through mesh(name, material, collide) and returns stand-ins as (id, x, y, yaw)."""
    town, ground = shapely.box(-TOWN, -TOWN, TOWN, TOWN), shapely.box(-GROUND, -GROUND, GROUND, GROUND)
    ring = town.difference(ground).difference(SEA)
    streets = [line.buffer(width / 2 + 2, cap_style="flat") for width, line in continued(roads)]
    for k in range(int((TOWN - GROUND) / STEP)):
        far = GROUND + 45 + k * STEP
        for s in (-1, 1):
            streets.append(LineString([(-TOWN, s * far), (TOWN, s * far)]).buffer(6.5, cap_style="flat"))
            streets.append(LineString([(s * far, -TOWN), (s * far, TOWN)]).buffer(6.5, cap_style="flat"))
    streets = unary_union(streets).simplify(0.2)
    blocks = ring.difference(streets).buffer(-1, join_style="mitre").buffer(1, join_style="mitre").simplify(0.3)
    mesh("Out_Road", "asphalt", False).flat(ring, 0)
    mesh("Out_Walk", "pavement", False).flat(blocks, kerb)
    land = shapely.box(-FAR, -FAR, FAR, FAR).difference(town).difference(SEA)
    mesh("Out_Land", "hill", False).flat(land, -0.3)
    mesh("Out_Sea", "water", False).flat(SEA.difference(ground), -0.6)
    # A sea wall where the land ends, so there is no gap to look under.
    for part in shapely.get_parts(shapely.orient_polygons(ring, exterior_cw=True)):
        pts = list(part.exterior.coords)
        for p, q in zip(pts, pts[1:]):
            if SEA.distance(Point((p[0] + q[0]) / 2, (p[1] + q[1]) / 2)) < 0.5:
                mesh("Out_Wall", "kerb", False).wall(p, q, -0.8, kerb)
    hills(mesh("Out_Hills", "hill", False), SEA)

    # Which buildings to repeat: ordinary ones, sorted by height. The city falls away from its middle.
    by_id = {}
    for b, poly in zip(buildings, shapes):
        at = b["at"]
        x0, y0, x1, y1 = poly.bounds
        if max(x1 - x0, y1 - y0) < 75 and poly.area > 220 and 6 < b["roof"] < 95:
            by_id[b["id"]] = (translate(poly, -at[0], -at[1]).simplify(0.5), b["roof"], b.get("turn", 0))
    rng = random.Random(4)
    picks = sorted(by_id, key=lambda i: by_id[i][1])
    picks = picks[::max(1, len(picks) // 110)]
    low = [i for i in picks if by_id[i][1] < 22]
    placed = []
    for block in [*shapely.get_parts(blocks), *shapely.get_parts(blank)]:
        if block.geom_type != "Polygon":
            continue
        room = block.buffer(-2.5)
        if room.is_empty or room.area < 300:
            continue
        shapely.prepare(room)
        x0, y0, x1, y1 = room.bounds
        taken = []
        for _ in range(int(room.area / 130)):
            x, y = rng.uniform(x0, x1), rng.uniform(y0, y1)
            away = max(abs(x), abs(y))
            near = max(0, 1 - (away - GROUND) / 900)
            pick = rng.choice(picks if rng.random() < 0.15 + 0.6 * near else low)
            shape, _, turn = by_id[pick]
            yaw = -turn + 90 * rng.randrange(4)
            spot = translate(rotate(shape, yaw, origin=(0, 0)), x, y)
            if room.contains(spot) and not any(spot.distance(other) < 1.5 for other in taken):
                taken.append(spot)
                placed.append((pick, round(x, 2), round(y, 2), round(yaw, 2)))
    return placed
