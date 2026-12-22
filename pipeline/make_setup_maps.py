"""Editor commandlet: check the copied packs and build L_Empty and L_Packs.

L_Empty is a lit ground plane. L_Packs lines up pieces of every pack and each hero, so a
package of it proves the copied content loads, renders and cooks.
Run it with pipeline/editor_script.ps1. The findings go to Saved/setup_maps.json.
"""
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import unreal as u

from tbs_editor import place, save, stage, view

registry = u.AssetRegistryHelpers.get_asset_registry()
registry.search_all_assets(True)
report = {"missing": {}, "placed": [], "not_found": []}


def check_dependencies():
    """Hard references from every copied package to a /Game package that is not here."""
    options = u.AssetRegistryDependencyOptions(
        include_soft_package_references=False, include_hard_package_references=True,
        include_searchable_names=False, include_soft_management_references=False,
        include_hard_management_references=False)
    names = {str(a.package_name) for a in registry.get_assets_by_path("/Game", recursive=True)}
    report["packages"] = len(names)
    for name in names:
        for dep in registry.get_dependencies(name, options) or []:
            dep = str(dep)
            if dep.startswith("/Game/") and dep not in names:
                report["missing"].setdefault(dep, []).append(name)


def find(folder, pattern, kind):
    """The shortest-named asset of a class in a folder whose name contains the pattern."""
    found = [a for a in registry.get_assets_by_path("/Game/" + folder, recursive=True)
             if pattern.lower() in str(a.asset_name).lower() and str(a.asset_class_path.asset_name) == kind]
    if not found:
        report["not_found"].append([folder, pattern, kind])
        return None
    return min(found, key=lambda a: (len(str(a.asset_name)), str(a.package_name))).get_asset()


def put(asset, x, y, yaw=0, gap=100, scale=1.0):
    """Stand an asset on the ground, its left side at x and its front at y. Return where it ends."""
    if asset is None:
        return x
    skeletal = isinstance(asset, u.SkeletalMesh)
    actor = place(u.SkeletalMeshActor if skeletal else u.StaticMeshActor, 0, 0, 0, 0, yaw)
    actor.set_actor_scale3d(u.Vector(scale, scale, scale))
    if skeletal:
        actor.skeletal_mesh_component.set_skinned_asset_and_update(asset)
        box = asset.get_bounds()
        origin, extent = box.origin, box.box_extent
    else:
        actor.static_mesh_component.set_static_mesh(asset)
        origin, extent = actor.get_actor_bounds(False)
    actor.set_actor_location(u.Vector(x + extent.x - origin.x, y - extent.y - origin.y, extent.z - origin.z), False, False)
    actor.set_actor_label(asset.get_name())
    row = {"asset": asset.get_path_name(), "metres": [round(2 * v / 100, 2) for v in (extent.x, extent.y, extent.z)]}
    if not skeletal:
        row["nanite"] = asset.get_editor_property("nanite_settings").get_editor_property("enabled")
        row["triangles"] = asset.get_num_triangles(0)
    row["materials"] = [m.material_interface.get_path_name() if m.material_interface else None
                        for m in asset.get_editor_property("materials" if skeletal else "static_materials")]
    report["placed"].append(row)
    return x + 2 * extent.x + gap


check_dependencies()

stage()
view("start", 0, 0, 160, 0, 0)
save("L_Empty")

stage()
S, K = "StaticMesh", "SkeletalMesh"
rows = [
    # front of the row, gap, scale, then folder / name / class
    (0, 60, 1, [("JRPG/Character", "SK_JRPG_Warrior3", K), ("JRPG/Character", "SK_JRPG_Caster", K),
             ("JRPG/Character", "SK_JRPG_MartialArtist", K), ("Characters", "SKM_Quinn_Simple", K),
             ("NPC_Characters_Pack", "NPC_Character_01_Full_01", K), ("Aliens_Warrior_Pack", "Alien_Warrior_01_Full_01", K),
             ("Sci_Fi_Mercenary_Pack", "SK_Robot_Full_01", K), ("Military_Drone", "SK_Military_Drone_01_Full", K),
             ("FPS_Pistol_Single", "SK_Pistol", K)]),
    (-500, 100, 1, [("Office_Asset_Kit", "MM00391", S), ("Office_Asset_Kit", "MM00899", S), ("Office_Asset_Kit", "MM00338", S),
                 ("Office_Environment", "MM142_PC_Monitor", S), ("ShopsAndRestaurants", "00106_Coffee_machine", S),
                 ("ShopsAndRestaurants", "00200_Drinks_Vending_Machine", S), ("ShopsAndRestaurants", "00099_Cash_Register", S),
                 ("City_Assets_Kit", "MM00281", S), ("City_Assets_Kit", "MM00015", S), ("City_Assets_Kit", "MM00284", S)]),
    (-1100, 200, 1, [("Vehicles_Vol1", "MM00588-Civilian_Car_01", S), ("City_Assets_Kit", "MM00274", S)]),
    # Authored up to 2.5 km tall. This scale gives towers of about 50 to 125 m.
    (-4500, 600, 0.05, [("Mega_City", "SM_building_01", S), ("Mega_City", "SM_building_03", S), ("Mega_City", "SM_building_07", S)]),
]
for y, gap, scale, pieces in rows:
    x = 0
    for folder, pattern, kind in pieces:
        x = put(find(folder, pattern, kind), x, y, 0, gap, scale)
view("characters", 450, 650, 150, -4, -90)
view("props", 700, 250, 170, -8, -90)
view("street", 900, 1600, 170, 4, -90)
save("L_Packs")

path = u.Paths.convert_relative_path_to_full(u.Paths.project_saved_dir()) + "setup_maps.json"
with open(path, "w") as f:
    json.dump(report, f, indent=1)
u.log("setup maps done: {} placed, {} not found, {} missing references".format(
    len(report["placed"]), len(report["not_found"]), len(report["missing"])))
