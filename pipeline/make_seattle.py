"""Editor commandlet: build L_Seattle, the whole city as a streaming map, from Saved/seattle.json and Saved/seattle_sites.json.

Run these first: seattle_layout.py, make_audio.py, make_characters.py, probe_props.py and make_buildings.py.
Meshes made from the map go to /Game/Derived/Seattle, which git ignores because it can be made again.
Meshes are only rebuilt when their triangles change, so a second run takes a fraction of the time.

Every building is one actor that streams in near the player, and has a plain twin that shows from far away.
The ground, the trees and the twins are always there.
"""
import importlib
import json
import math
import shutil
import sys
from collections import defaultdict
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import unreal as u

import tbs_data as d
import tbs_editor as ed

importlib.reload(ed)
importlib.reload(d)
SQUARE, REACH = 12800, 32000          # the streaming squares, and how near they load, in centimetres
city = json.loads((d.saved / "seattle.json").read_text())
sites = json.loads((d.saved / "seattle_sites.json").read_text())
WALKED = {"asphalt", "pavement", "plaza", "kerb", "grass", "water"}
FLOORS = {1: "carpet", 2: "floorwood", 3: "marble", 4: "marble", 5: "marble", 6: "marble", 7: "floorwood", 8: "floorwood", 9: "floorwood", 10: "concrete"}
d.stamp("reading")

# ---------------------------------------------------------------- meshes
meshes = city["meshes"]
number = {s["id"]: i for i, s in enumerate(sites)}
types = {s["id"]: s["type"] for s in sites}
made = {}
for name, data in meshes.items():
    kind, _, rest = name.partition("_")
    if kind == "Far":
        top = meshes["FarTop_" + rest]
        base = len(data["v"])
        both = {"material": data["material"], "v": data["v"] + top["v"], "uv": data["uv"] + top["uv"], "t": data["t"] + [i + base for i in top["t"]]}
        made[name] = d.build(name, both, collide=False, top="roof")
    elif kind == "Slab":
        made[name] = d.build(name, {**data, "material": "ceiling"}, top=FLOORS.get(types[rest.rsplit("_", 1)[0]], "carpet"))
    elif kind in ("Walls", "Block", "Shore"):
        made[name] = d.build(name, data, nanite=False)
    elif kind != "FarTop":
        # The paint lies 1 cm above the road, finer than Nanite keeps a mesh that size.
        made[name] = d.build(name, data, nanite=not kind.startswith("Paint"), collide=data["collide"] and data["material"] in WALKED)
d.stamp(f"{len(made)} meshes, {d.save_meshes()} of them new,")

# ---------------------------------------------------------------- the map
# A streaming map keeps each actor in its own file, so the last map's files must go first. Only this script writes them.
content = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_content_dir()))
u.EditorLoadingAndSavingUtils.new_blank_map(False)
for old in ("__ExternalActors__", "__ExternalObjects__"):
    folder = content / old / "TBS/Maps/L_Seattle"
    if folder.exists():
        shutil.rmtree(folder)
(content / "TBS/Maps/L_Seattle.umap").unlink(missing_ok=True)
d.sky(True)
if not u.TBSTools.stream(SQUARE, REACH):
    raise RuntimeError("the map does not stream")


def place(cls, x=0, y=0, z=0, yaw=0, label="", box=None):
    """An actor that streams with a box of the map, or is always there."""
    actor = ed.place(cls, x, y, z, 0, yaw)
    if label:
        actor.set_actor_label(label)
    actor.set_editor_property("is_spatially_loaded", box is not None)
    if box:
        actor.set_editor_property("stream_box", box)
    return actor


street = place(u.TBSBuilding, label="Streets")
for name, mesh in made.items():
    kind = name.split("_")[0]
    if kind == "Block":
        street.add_collision(mesh)
    elif kind == "Shore":
        street.add_shore(mesh)
    elif kind == "Out":
        part = street.add_pieces(mesh, [u.Transform()], None, False)
        if name in ("Out_Hills", "Out_Land"):
            part.set_cast_shadow(False)          # too far off for it: their own shadows break into dark patches
    elif kind not in ("Slab", "Walls", "Far"):
        street.add_pieces(mesh, [u.Transform()], None, meshes[name]["material"] in WALKED and kind != "KerbTops")
d.stamp("streets")

# Beyond the mapped square: the stand-ins of ordinary buildings, repeated. They never load anything better.
outskirts = place(u.TBSBuilding, label="Outskirts")
beyond = defaultdict(list)
for pick, x, y, yaw in city["beyond"]:
    beyond[pick].append(d.at(x * 100, y * 100, 0, yaw))
for pick, spots in beyond.items():
    outskirts.add_pieces(made["Far_" + pick], spots, None, False)
d.stamp(f"{len(city['beyond'])} buildings beyond the edge")

boxes, fronts = {}, []
for b in city["buildings"]:
    cx, cy = b["at"]
    points = [p for runs in b["walls"] for a, c, _ in runs for p in (a, c)]
    xs, ys = [p[0] for p in points], [p[1] for p in points]
    box = boxes[b["id"]] = u.Box(u.Vector(min(xs) * 100, min(ys) * 100, 0), u.Vector(max(xs) * 100, max(ys) * 100, b["roof"] * 100))
    label = b["name"] or b["id"]
    actor = place(u.TBSBuilding, cx * 100, cy * 100, 0, 0, label, box)
    actor.set_editor_property("site", number[b["id"]])
    d.pieces(actor, b["pieces"], b["blue"], (cx, cy))
    post = d.POST[b["post"]]
    if b["fill"]:
        actor.add_packed(d.CUBE, [n for x, y, z, wide, deep, high, yaw in b["fill"] for n in (x - cx, y - cy, z + high / 2, yaw, deep, wide, high)], "Facade", post)
    if b["posts"]:
        actor.add_packed(d.CUBE, [n for x, y, z, wide, high, yaw in b["posts"] for n in (x - cx, y - cy, z + high / 2, yaw, wide, wide, high)], "None", post)
    for kind, surface in (("metal", "metal"), ("pane", "glass")):
        parts = b.get("entry", {}).get(kind)
        if parts:
            actor.add_packed(d.CUBE, [n for x, y, z, deep, across, tall, yaw in parts for n in (x - cx, y - cy, z + tall / 2, yaw, deep, across, tall)], "None", d.SURFACES[surface])
    actor.add_collision(made["Walls_" + b["id"]])
    # A floor on every storey and a roof on each part. Floors lie 1 cm proud of the pavement and of a roof below.
    split = b["tower_floor"]
    tops = sorted({round(v[2] / 100, 3) for v in meshes["FarTop_" + b["id"]]["v"]})
    for volume, levels in enumerate((b["floors"][:split], b["floors"][split:])):
        slab = made.get(f"Slab_{b['id']}_{volume}")
        if not slab:
            continue
        if levels and not b["own"]:
            actor.add_packed(slab, [n for z in levels for n in (0, 0, z + 0.01, 0, 1, 1, 1)], "Slab", None, True)
        roof = actor.add_packed(slab, [0, 0, tops[min(volume, len(tops) - 1)], 0, 1, 1, 1], "Roof", None, True)
        roof.set_material(1, d.SURFACES["roof"])
    for level in b["levels"]:
        front = place(u.TBSBuilding, cx * 100, cy * 100, 0, 0, f"Front {len(fronts) + 2}", box)
        d.pieces(front, level["pieces"], b["blue"], (cx, cy))
        fronts.append(front)
    far = place(u.TBSFar, cx * 100, cy * 100, 0, 0, "Far " + label)
    far.set_editor_property("site", number[b["id"]])
    far.show(made["Far_" + b["id"]])
d.stamp(f"{len(city['buildings'])} buildings")

# ---------------------------------------------------------------- street things
tiles = defaultdict(lambda: defaultdict(list))


def drop(mesh, x, y, spot):
    tiles[math.floor(x * 100 / SQUARE), math.floor(y * 100 / SQUARE)][mesh].append(spot)


def spots(kind):
    return [(x, y, d.at(x * 100, y * 100, z * 100, yaw, s, s, s)) for x, y, z, yaw, s in city["props"].get(kind, [])]


for kind in city["props"]:
    if kind.startswith("SM_"):
        mesh = d.kit[kind].get_asset()
    elif kind in d.STREET:
        mesh = u.load_asset(d.props["props"][d.STREET[kind]]["path"])
    else:
        continue
    for x, y, spot in spots(kind):
        drop(mesh, x, y, spot)
for i, (x, y, z, yaw, s) in enumerate(city["props"]["car"]):
    spot = d.at(x * 100, y * 100, z * 100, yaw - 90)
    for path, local in d.car(i):
        drop(u.load_asset(path), x, y, local.multiply(spot))
for (i, j), kinds in tiles.items():
    # Slightly inside its square, so it loads with that square alone.
    box = u.Box(u.Vector(i * SQUARE + 100, j * SQUARE + 100, 0), u.Vector((i + 1) * SQUARE - 100, (j + 1) * SQUARE - 100, 1000))
    actor = place(u.TBSBuilding, 0, 0, 0, 0, f"Things {i} {j}", box)
    for mesh, places in kinds.items():
        actor.add_pieces(mesh, places, None, False)
trees = spots("tree")
wood = place(u.TBSBuilding, label="Trees")
for i, path in enumerate(d.TREES):
    wood.add_pieces(d.tree(path), [spot for _, _, spot in trees[i::len(d.TREES)]], None, False)
d.stamp(f"street furniture and cars in {len(tiles)} squares")

# ---------------------------------------------------------------- the two buildings furnished by hand
def furnish(label, name, room, x, y, z, yaw, box, movable=False):
    actor = place(u.TBSBuilding, x, y, z, yaw, label, box)
    if movable:
        actor.set_movable()
    for mesh in d.room_meshes(name, room):
        actor.add_pieces(mesh, [u.Transform()])
    by_path = defaultdict(list)
    for path, px, py, pz, turn, scale in room["props"]:
        by_path[path].append(d.at(px, py, pz, turn, scale, scale, scale))
    for path, places in by_path.items():
        actor.add_pieces(u.load_asset(path), places)
    for lx, ly, lz, long, wide, lumens, reach in room["lights"]:
        actor.add_light(u.Vector(lx, ly, lz), u.Vector2D(long, wide), lumens, reach)
    return actor


def door(label, leaf, x, y, z, yaw, box, width, title="", street_door=True, speed=3.0, high=270):
    actor = place(u.TBSDoor, x, y, z, yaw, label, box)
    for key, value in {"leaf": leaf, "leaf_width": width, "leaf_height": high, "title": title, "street": street_door, "speed": speed}.items():
        actor.set_editor_property(key, value)
    return actor


def inside(room, forward, side=0.0):
    """A place in a room, in centimetres: metres out of the front door and along the wall."""
    a = u.MathLibrary.degrees_to_radians(room["yaw"])
    c, s = u.MathLibrary.cos(a), u.MathLibrary.sin(a)
    return (room["at"][0] + c * forward - s * side) * 100, (room["at"][1] + s * forward + c * side) * 100


shop, tower = city["rooms"]["shop"], city["rooms"]["tower"]
shop_box, tower_box = boxes[shop["id"]], boxes[tower["id"]]
leaf, lift_leaf = d.room_meshes("Leaf", shop["leaf"])[0], d.room_meshes("LiftLeaf", tower["lift_leaf"])[0]
sx, sy = inside(shop, 0)
furnish("Shop", "Shop", shop["shop"], sx, sy, shop["z"] * 100, shop["yaw"], shop_box)
door("Shop door", leaf, sx, sy, shop["z"] * 100, shop["yaw"], shop_box, 120, "Urban Outfitters")
tx, ty = inside(tower, 0)
floors = [z * 100 for z in tower["floors"]]
furnish("Lobby", "Lobby", tower["lobby"], tx, ty, floors[0], tower["yaw"], tower_box)
door("Tower door", leaf, tx, ty, floors[0], tower["yaw"], tower_box, 120, "Century Square")
office = furnish("Office", "Office", tower["office"], tx, ty, floors[1], tower["yaw"], tower_box, True)
lx, ly = inside(tower, tower["lift"])
cabin = furnish("Lift cabin", "Cabin", tower["cabin"], lx, ly, floors[0], tower["yaw"], tower_box, True)
cx, cy = inside(tower, tower["lift"] + 1.34)
wx, wy = inside(tower, -14.1)
lift = place(u.TBSLift, lx, ly, floors[0], tower["yaw"], "Lift", tower_box)
for key, value in {
        "cabin": cabin, "office": office, "fronts": fronts, "floors": floors, "title": "Century Square",
        "cabin_door": door("Cabin doors", lift_leaf, cx, cy, floors[0], tower["yaw"], tower_box, 80, "", False, 2.5, 240),
        "lobby_door": door("Lobby lift doors", lift_leaf, wx, wy, floors[0], tower["yaw"], tower_box, 80, "", False, 2.5, 240),
        "office_door": door("Office lift doors", lift_leaf, wx, wy, floors[1], tower["yaw"], tower_box, 80, "", False, 2.5, 240)}.items():
    lift.set_editor_property(key, value)
if len(floors) != len(fronts) + 1:
    raise RuntimeError(f"{len(floors)} floors but {len(fronts)} fronts")
d.save_meshes()
d.stamp("rooms")

# ---------------------------------------------------------------- what the game looks up
data = d.lookups({**tower, "leaf": shop["leaf"]})
data.set_editor_property("is_spatially_loaded", False)
for key, value in {"roads": [u.Vector4(*(v * 100 for v in line[:4])) for line in city["lines"]], "edge": 1000, "road_widths": [line[4] * 100 for line in city["lines"]],
                   "parks": [u.Vector2D(x * 100, y * 100) for x, y in city["parks"]]}.items():
    data.set_editor_property(key, value)
count = u.TBSTools.load_sites(data, str(d.saved / "seattle_sites.json"))
if count != len(sites):
    raise RuntimeError(f"{count} of {len(sites)} sites")
if not u.TBSTools.load_streets(data, str(d.saved / "seattle_streets.json")):
    raise RuntimeError("no routes for the traffic")
d.stamp("audio and characters")

# ---------------------------------------------------------------- start, measuring places and paths
for start in ed.actors.get_all_level_actors():
    if isinstance(start, u.PlayerStart):
        start.set_actor_location_and_rotation(u.Vector(city["start"][0] * 100, city["start"][1] * 100, 15 + 92), u.Rotator(roll=0, pitch=0, yaw=-90), False, False)


def person(name, x, y, z, yaw, mode="stand", pitch=0):
    actor = ed.place(u.TargetPoint, x, y, z + 91, pitch, yaw)
    actor.set_editor_property("tags", ["TBSPerf", name, mode])


ax, ay, bx, by, wide = city["avenue"]
heading = u.MathLibrary.make_rot_from_x(u.Vector(ax - bx, ay - by, 0)).yaw
span = ((bx - ax) ** 2 + (by - ay) ** 2) ** 0.5
side = 1.6
px, py = bx - (bx - ax) / span * 14, by - (by - ay) / span * 14
person("1_start", 0, 1100, 15, -90)
person("2_avenue", px * 100, py * 100, 0, heading)
person("3_avenue_sprint", px * 100, py * 100, 0, heading, "sprint")
person("4_shop", *inside(shop, -2.4, 1.5), shop["z"] * 100, shop["yaw"] + 180)
person("5_lobby", *inside(tower, -2.4, 1.5), floors[0], tower["yaw"] + 180)
person("6_office", *inside(tower, -9.0, 0.5), floors[23], tower["yaw"], "office", -6)
person("7_fight", 0, 1100, 15, -90, "fight")
person("8_tower", *inside(tower, 22, 8), 15, tower["yaw"] + 168, "stand", 14)
ed.view("9_above", -9000, 16000, 9000, -28, -62)
# The longest straight street in the city, and a flight from corner to corner: both cross many streaming squares.
ax, ay, bx, by, _ = max((line for line in city["lines"] if line[4] > 10), key=lambda line: math.dist(line[:2], line[2:4]))
far = math.dist((ax, ay), (bx, by))
person("a_long_sprint", (ax + (bx - ax) * 12 / far) * 100, (ay + (by - ay) * 12 / far) * 100, 15, math.degrees(math.atan2(by - ay, bx - ax)), "sprint")
ed.place(u.TargetPoint, -90000, -90000, 7000, -12, 45).set_editor_property("tags", ["TBSPerf", "b_flight", "flight"])

if not u.TBSTools.build_paths(u.Vector(0, 0, 200), u.Vector(13000, 13000, 700)):
    raise RuntimeError("the navigation mesh is empty")
for actor in ed.actors.get_all_level_actors():
    if not isinstance(actor, (u.TBSBuilding, u.TBSDoor, u.TBSLift, u.TBSFar)):
        try:
            actor.set_editor_property("is_spatially_loaded", False)
        except Exception as problem:          # some of the engine's own actors decide for themselves
            u.log(f"city: {actor.get_actor_label()}: {problem}")
d.stamp("paths")
ed.save("L_Seattle")
d.stamp("saving")
u.log(f"seattle done: {len(city['buildings'])} buildings, {len(fronts)} fronts, {len(tiles)} squares of things, {count} sites")
