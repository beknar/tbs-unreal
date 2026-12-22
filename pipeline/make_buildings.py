"""Editor commandlet: build L_Buildings, a street of ten common buildings made from the City pack.

The layouts come from building_kit.py. Run with pipeline/editor_script.ps1.
Findings go to Saved/buildings.json, and the piece sizes to Saved/kit_bounds.json.
"""
import importlib
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import unreal as u

import building_kit as kit
import tbs_editor as ed

importlib.reload(kit)
saved = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_saved_dir()))
registry = u.AssetRegistryHelpers.get_asset_registry()
registry.search_all_assets(True)

meshes, sizes = {}, {}
for asset in registry.get_assets_by_path("/Game/City/Assets", recursive=True):
    if str(asset.asset_class_path.asset_name) != "StaticMesh":
        continue
    mesh = asset.get_asset()
    box = mesh.get_bounding_box()
    meshes[mesh.get_name()] = mesh
    sizes[mesh.get_name()] = {
        "min": [box.min.x, box.min.y, box.min.z], "max": [box.max.x, box.max.y, box.max.z],
        "nanite": mesh.get_editor_property("nanite_settings").enabled, "tris": mesh.get_num_triangles(0)}
(saved / "kit_bounds.json").write_text(json.dumps(sizes))


def material(name):
    hits = [a for a in registry.get_assets_by_path("/Game/City/Materials", recursive=True) if str(a.asset_name) == name]
    if not hits:
        raise RuntimeError("no material " + name)
    return hits[0].get_asset()


CUBE = u.load_asset("/Engine/BasicShapes/Cube")
SLABS = {"roof": material("MI_Bitumen_WS"), "concrete": material("MI_MT00188-Concrete_Rough_WS"),
         "pavement": material("MI_Pavement_01_WS")}

# The pack's glass turns chalky in direct sun: it is mostly diffuse, with bright curtains and dust.
# Real reflective glass has almost no diffuse part, so ours is metallic, tinted and clean.
ROOMS = {"Glass Metallic": 0.95, "Curtain Brightness": 0.1, "Window Roughness": 0.15, "Day Interior Emissive": 0.05}
BLUE = {"MI_SM_Interior_Day_Square": ed.instance(
    "MI_Glass_Blue_Rooms", material("MI_SM_Interior_Day_Square"), ROOMS, {"Glass BaseColor": (0.17, 0.25, 0.33, 1)})}
# Corner pieces have no curtain layer over the glass, so the same tint would look paler there.
BLUE["MI_SM_Interior_Day_NoInt"] = ed.instance(
    "MI_Glass_Blue_Plain", material("MI_SM_Interior_Day_NoInt"), ROOMS, {"Glass BaseColor": (0.1, 0.155, 0.215, 1)})
BLUE["MI_Black_Window"] = ed.instance(
    "MI_Glass_Blue_Solid", material("MI_Black_Window"),
    {"Metallic Constant": 1.0, "Roughness Constant": 0.06, "Dust Opacity": 0.03, "Normal Strength": 0.0},
    {"Base Color Constant": (0.17, 0.25, 0.33, 1)})

KERB = 15           # the road section's pavement height
FRONT = 1750        # building line, measured from the middle of the road
ROAD_HALF = 1400
GAP = 400


def slab(actor, centre, size, name):
    actor.add_pieces(CUBE, [u.Transform(u.Vector(*centre), u.Rotator(), u.Vector(*(v / 100 for v in size)))], SLABS[name])


def build(b, x, y, yaw):
    actor = ed.place(u.TBSBuilding, x, y, KERB, 0, yaw)
    actor.set_actor_label(b.name)
    for name, places in sorted(b.pieces.items()):
        pieces = actor.add_pieces(meshes[name], [u.Transform(u.Vector(px, py, pz), u.Rotator(roll=0, pitch=0, yaw=turned), u.Vector(1, 1, 1))
                                        for px, py, pz, turned in places])
        for slot, entry in enumerate(meshes[name].static_materials if b.blue_glass else ()):
            if entry.material_interface.get_name() in BLUE:
                pieces.set_material(slot, BLUE[entry.material_interface.get_name()])
    for centre, size, name in b.slabs:
        slab(actor, centre, size, name)
    return actor


ed.stage(ground_z=-5)
report = []
ends = []
for row, facing in ((kit.NORTH, 90), (kit.SOUTH, -90)):
    x = 0
    for make in row:
        b = make(sizes)
        problems = kit.check(b)
        if problems:
            raise RuntimeError(f"{b.name}: {problems[:3]}")
        width, depth = kit.footprint(b)
        # North fronts face +Y and run towards +X; south fronts face -Y and run towards -X.
        build(b, x if facing == 90 else x + width, -FRONT if facing == 90 else FRONT, facing)
        report.append({"name": b.name, "x": x, "width": width, "depth": depth, "top": b.top,
                       "side": "north" if facing == 90 else "south",
                       "pieces": sum(map(len, b.pieces.values())), "kinds": len(b.pieces)})
        x += width + GAP
    ends.append(x)
length = max(ends)

# The street: 4 m road sections, and pavement under the buildings.
street = ed.place(u.TBSBuilding)
street.set_actor_label("Street")
first, last = -3000, length + 3000
road = meshes["SM_MM00266-3Lane_wp_Straight_01"]
street.add_pieces(road, [u.Transform(u.Vector(x, 0, 0), u.Rotator(), u.Vector(1, 1, 1)) for x in range(first, int(last), 400)])
for side in (-1, 1):
    slab(street, ((first + last) / 2 - 200, side * (ROAD_HALF + 2500), KERB - 25), (last - first, 5000, 50), "pavement")


def furniture(name, spots):
    hits = [a for a in registry.get_assets_by_path("/Game/City_Assets_Kit", recursive=True)
            if name in str(a.asset_name) and str(a.asset_class_path.asset_name) == "StaticMesh"]
    mesh = min(hits, key=lambda a: len(str(a.asset_name))).get_asset()
    street.add_pieces(mesh, [u.Transform(u.Vector(x, y, KERB), u.Rotator(roll=0, pitch=0, yaw=yaw), u.Vector(1, 1, 1)) for x, y, yaw in spots])


furniture("MM00284_Exterior_Light", [(x, side * 1180, 90 * side) for x in range(600, int(length), 2400) for side in (-1, 1)])
furniture("MM00015-Street_Bench", [(x, side * 1500, 90 * side) for x in range(1800, int(length), 4800) for side in (-1, 1)])
furniture("MM00281_Fire_Hydrant", [(3200, -1200, 0), (9800, 1200, 0)])

# The hero, for scale.
hero = ed.place(u.SkeletalMeshActor, 1180, -1480, KERB, 0, 0)
hero.skeletal_mesh_component.set_skinned_asset_and_update(u.load_asset("/Game/JRPG/Character/SK_JRPG_Warrior3"))

eye = KERB + 165
ed.view("1_street", -1400, 700, eye, 6, -4)
ed.view("2_glass_tower", 5200, 1500, eye, 32, -140)
ed.view("3_glass_close", 1000, -900, eye, 12, -75)
ed.view("4_north_side", 7600, 1500, eye + 400, 14, -65)
ed.view("5_south_side", 4200, -1500, eye + 400, 14, 40)
ed.view("6_overview", -6500, 9500, 11000, -28, -42)
garage = next(row for row in report if row["name"] == "Parking garage")
ed.view("7_garage", garage["x"] - 300, -900, eye + 200, 6, 60)
ed.save("L_Buildings")

(saved / "buildings.json").write_text(json.dumps({"length": length, "buildings": report}, indent=1))
u.log(f"buildings done: {len(report)} buildings, street {length / 100:.0f} m")
