"""Editor commandlet: build one mapped city as a streaming map, from what city_layout.py wrote to Saved/cities/<id>.

    pipeline\\editor_script.ps1 pipeline\\make_city.py -City warsaw

Run these first: city_layout.py, make_audio.py, make_characters.py, probe_props.py and make_buildings.py.
Meshes made from the map go to /Game/Derived/<City>, which git ignores because it can be made again.
Meshes are only rebuilt when their triangles change, so a second run takes a fraction of the time.

The buildings of each streaming square are one actor that comes in near the player, and have one plain twin that shows from
far away. The ground, the roofs, the trees and the twins are always there.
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

import cities
import tbs_data as d
import tbs_editor as ed

importlib.reload(ed)
importlib.reload(d)
CITY = cities.chosen()
HERE = cities.PLACES[CITY]
LEVEL, FOLDER = HERE["level"], HERE["level"][2:]
SQUARE, REACH = cities.SQUARE * 100, 32000          # the streaming squares, and how near they load, in centimetres
saved = cities.folder(CITY)
city = json.loads((saved / "layout.json").read_text())
START = city["start"]
WALKED = {"asphalt", "pavement", "plaza", "kerb", "grass", "water", "concrete"}
d.stamp("reading")

# ---------------------------------------------------------------- meshes
# What an earlier layout made and this one does not. The editor would take a second for each, looking for who uses it.
folder = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_content_dir())) / "Derived" / FOLDER
gone = [f for f in folder.glob("SM_*.uasset") if f.stem[3:] not in city["meshes"]]
for f in gone:
    f.unlink()
if gone:
    d.stamp(f"{len(gone)} meshes no longer wanted")
made = {}
for name, data in city["meshes"].items():
    kind = name.split("_")[0]
    # Nobody sees the collision, and the paint lies 1 cm above the road, finer than Nanite keeps a mesh that size.
    made[name] = d.build_file(name, saved / "meshes" / (name + ".bin"), data, FOLDER, nanite=kind not in ("Walls", "Block", "Shore") and not kind.startswith("Paint"),
                              collide=data["collide"] and (kind in ("Walls", "Block", "Shore", "Plain", "Pyramid") or data["surfaces"][0] in WALKED))
    if len(d.made_meshes) >= 400:
        d.save_meshes()
d.save_meshes()
d.stamp(f"{len(made)} meshes, {d.count_new()} of them new,")
# ---------------------------------------------------------------- the map
# A streaming map keeps each actor in its own file, so the last map's files must go first. Only this script writes them.
content = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_content_dir()))
u.EditorLoadingAndSavingUtils.new_blank_map(False)
for old in ("__ExternalActors__", "__ExternalObjects__"):
    folder = content / old / "TBS/Maps" / LEVEL
    if folder.exists():
        shutil.rmtree(folder)
(content / f"TBS/Maps/{LEVEL}.umap").unlink(missing_ok=True)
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
    kind, surface = name.split("_")[0], city["meshes"][name]["surfaces"][0]
    if kind == "Block":
        street.add_collision(mesh)
    elif kind == "Shore":
        street.add_shore(mesh)
    elif kind == "Out":
        part = street.add_pieces(mesh, [u.Transform()], None, False)
        if name in ("Out_Hills", "Out_Land"):
            part.set_cast_shadow(False)          # too far off for it: their own shadows break into dark patches
    elif kind not in ("Walls", "Far", "Roof", "Stand"):
        street.add_pieces(mesh, [u.Transform()], None, kind in ("Plain", "Pyramid") or (surface in WALKED and kind not in ("KerbTops", "Quay")))
d.stamp("streets")

# Beyond the mapped square: the twins of ordinary buildings, repeated. They never load anything better.
outskirts = place(u.TBSBuilding, label="Outskirts")
beyond = defaultdict(list)
for pick, x, y, yaw in city["beyond"]:
    beyond[pick].append(d.at(x * 100, y * 100, 0, yaw))
for pick, spots in beyond.items():
    outskirts.add_pieces(made["Stand_" + pick], spots, None, False)
d.stamp(f"{len(city['beyond'])} buildings beyond the edge")

boxes, fronts, laid = {}, [], 0
LOOKS = {**d.POST, "glass": d.SURFACES["glass"]}
for block in city["blocks"]:
    key, (cx, cy), (x0, y0, x1, y1) = block["key"], block["at"], block["box"]
    box = u.Box(u.Vector(x0 * 100, y0 * 100, 0), u.Vector(x1 * 100, y1 * 100, block["top"] * 100))
    actor = place(u.TBSBuilding, cx * 100, cy * 100, 0, 0, "Block " + key, box)
    actor.set_editor_property("sites", block["sites"])
    actor.set_editor_property("block", key)
    for mesh, look, kind, numbers, shares in json.loads((saved / "blocks" / (key + ".json")).read_text()):
        laid += len(numbers) // 7
        if mesh == "cube":
            part = actor.add_packed(d.CUBE, numbers, kind, LOOKS[look])
        else:
            part = d.facade(actor, mesh, numbers, look == "blue")
        actor.set_shares(part, shares)
    actor.add_collision(made["Walls_" + key])
    far = place(u.TBSFar, cx * 100, cy * 100, 0, 0, "Far " + key)
    far.set_editor_property("sites", block["sites"])
    far.set_editor_property("block", key)
    far.show(made["Far_" + key])
    street.add_pieces(made["Roof_" + key], [u.Transform(u.Vector(cx * 100, cy * 100, 0), u.Rotator(), u.Vector(1, 1, 1))], None, False)
    for each in block["sites"]:
        b = city["buildings"][each]
        boxes[b["id"]] = box
        for level in b["fronts"]:
            front = place(u.TBSBuilding, cx * 100, cy * 100, 0, 0, f"Front {len(fronts) + 2}", box)
            for mesh, look, kind, numbers in level:
                d.facade(front, mesh, numbers, look == "blue")
            fronts.append(front)
d.stamp(f"{len(city['buildings'])} buildings in {len(city['blocks'])} blocks, {laid:,} pieces")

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
hand = None
if CITY == "seattle":
    import seattle_furnish
    importlib.reload(seattle_furnish)
    hand = seattle_furnish.furnish_all(city, boxes, fronts, place)
    d.save_meshes()
    d.stamp("rooms")

# ---------------------------------------------------------------- what the game looks up
data = d.lookups(json.loads((d.saved / "leaves.json").read_text()))
data.set_editor_property("is_spatially_loaded", False)
for key, value in {"roads": [u.Vector4(*(v * 100 for v in line[:4])) for line in city["lines"]], "edge": HERE["half"], "id": CITY, "place_name": HERE["name"].upper(), "shift": u.Vector2D(START[0] * 100, (START[1] - 11) * 100), "road_widths": [line[4] * 100 for line in city["lines"]],
                   "parks": [u.Vector2D(x * 100, y * 100) for x, y in city["parks"]], "first_water": city["first_water"]}.items():
    data.set_editor_property(key, value)
count = u.TBSTools.load_sites(data, str(saved / "sites.json"))
if count != len(city["buildings"]):
    raise RuntimeError(f"{count} of {len(city['buildings'])} sites")
if not u.TBSTools.load_streets(data, str(saved / "streets.json")):
    raise RuntimeError("no routes for the traffic")
d.stamp("audio and characters")

# ---------------------------------------------------------------- start, measuring places and paths
for start in ed.actors.get_all_level_actors():
    if isinstance(start, u.PlayerStart):
        start.set_actor_location_and_rotation(u.Vector(START[0] * 100, START[1] * 100, 15 + 92), u.Rotator(roll=0, pitch=0, yaw=-90), False, False)


def person(name, x, y, z, yaw, mode="stand", pitch=0):
    actor = ed.place(u.TargetPoint, x, y, z + 91, pitch, yaw)
    actor.set_editor_property("tags", ["TBSPerf", name, mode])


ax, ay, bx, by, wide = city["avenue"]
heading = u.MathLibrary.make_rot_from_x(u.Vector(ax - bx, ay - by, 0)).yaw
span = ((bx - ax) ** 2 + (by - ay) ** 2) ** 0.5
side = 1.6
px, py = bx - (bx - ax) / span * 14, by - (by - ay) / span * 14
sx, sy = START[0] * 100, START[1] * 100
person("1_start", sx, sy, 15, -90)
person("2_avenue", px * 100, py * 100, 0, heading)
person("3_avenue_sprint", px * 100, py * 100, 0, heading, "sprint")
person("7_fight", sx, sy, 15, -90, "fight")
if hand:
    hand.places(person)
ed.view("9_above", sx - 9000, sy + 14900, 9000, -28, -62)
# The longest straight street in the city, and a flight from corner to corner: both cross many streaming squares.
ax, ay, bx, by, _ = max((line for line in city["lines"] if line[4] > 10), key=lambda line: math.dist(line[:2], line[2:4]))
far = math.dist((ax, ay), (bx, by))
person("a_long_sprint", (ax + (bx - ax) * 12 / far) * 100, (ay + (by - ay) * 12 / far) * 100, 15, math.degrees(math.atan2(by - ay, bx - ax)), "sprint")
corner = HERE["half"] * 90 if CITY == "seattle" else HERE["half"] * 45
ed.place(u.TargetPoint, -corner, -corner, 7000 if CITY == "seattle" else 9000, -12, 45).set_editor_property("tags", ["TBSPerf", "b_flight", "flight"])

if not u.TBSTools.build_paths(u.Vector(sx, sy - 1100, 200), u.Vector(HERE.get("walk", 130) * 100, HERE.get("walk", 130) * 100, 700)):
    raise RuntimeError("the navigation mesh is empty")
for actor in ed.actors.get_all_level_actors():
    if not isinstance(actor, (u.TBSBuilding, u.TBSDoor, u.TBSLift, u.TBSFar)):
        try:
            actor.set_editor_property("is_spatially_loaded", False)
        except Exception as problem:          # some of the engine's own actors decide for themselves
            u.log(f"city: {actor.get_actor_label()}: {problem}")
d.stamp("paths")
ed.save(LEVEL)
d.stamp("saving")
u.log(f"{CITY} done: {len(city['buildings'])} buildings, {len(fronts)} fronts, {len(tiles)} squares of things, {count} sites")
