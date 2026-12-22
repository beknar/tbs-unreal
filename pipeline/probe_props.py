"""Editor commandlet: measure the props used by the Seattle map and split the cars into their parts.

Writes Saved/props.json: {"props": {name: {path, min, max, tris, nanite, materials}}, "cars": {name: {size, parts}}}.
Run with pipeline/editor_script.ps1.
"""
import json
from pathlib import Path

import unreal as u

saved = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_saved_dir()))
registry = u.AssetRegistryHelpers.get_asset_registry()
registry.search_all_assets(True)

CITY = "/Game/City_Assets_Kit/Assets/"
OFFICE = "/Game/Office_Environment/Assets/"
SHOPS = "/Game/ShopsAndRestaurants/"
WANTED = {
    CITY: """SM_MM00015-Street_Bench_fbx SM_MM00268-Bench_fbx SM_MM00374_Stone_Bench_fbx SM_MM00270_Parking_Meter_fbx SM_MM00272_Bollard_1_fbx
        SM_MM00274_Bus_Stop_fbx SM_MM00277_Traffic_Light_Car_fbx SM_MM00277_Traffic_Light_fbx SM_MM00277_Traffic_Light_Over_Road_fbx
        SM_MM00277_Traffic_Light_Pedestrian_fbx SM_MM00278_Trashcan_1_fbx SM_MM00314_Trashcan_2_fbx SM_MM00281_Fire_Hydrant
        SM_MM00284_Exterior_Light_Streetlight_fbx SM_MM00284_Exterior_Light_Bell_fbx SM_MM00291_Street_Post_Box_fbx SM_MM00354_Exterior_Planter_fbx
        SM_MM00355_Exterior_Planter_fbx SM_MM00357_Exterior_Planter_01_fbx SM_MM00357_Exterior_Planter_03_fbx SM_MM00511_Fountain_fbx
        SM_MM00407_Fountain_fbx SM_MM00372_Street_Advert_fbx SM_MM00273_Power_Box_fbx SM_MM00287_Manhole_Cover""",
    OFFICE: """SM_MM00132-Indoor_Palm_02 SM_MM00132-Indoor_Palm_03 SM_MM43_PC_Chair SM_MM00144_Ceilling_Lights_3m SM_MM00336_Reception_Table_02
        SM_MM00337_Reception_Sofa_Kit_big SM_MM00337_Reception_Sofa_Kit_small SM_MM00337_Reception_Sofa_Kit_table SM_MM00390_Printer
        SM_MM00395_Shelving SM_MM00397_White_Board_MM00397_White_Board_01 SM_MM00404_Pc_Set_Up_Screen SM_MM00406_Office_Desk SM_MM00408_Water_Dispenser
        SM_MM00410_Drawers SM_MM00439_Wall_Paintings_03 SM_MM00848_Boardroom_Table SM_MM00358_Interior_Planter_Square SM_Shrub_01 SM_Shrub_02 SM_Fern_01
        SM_MM00500_Laptop SM_MM00267_Planters_Freestanding_1 SM_ST36-Office_Ceiling_Light_Induvidual_5B6914CC SM_MM00403_Trashcan
        SM_MM39_Information_Screen_No_bracket""",
    SHOPS: """SM_MM00077-Mannequin_01 SM_MM00165_Standalone_Shelving_2m SM_MM00165_Standalone_Shelving_2m_v2 SM_MM00165_Standalone_Shelving_2m_v3
        SM_MM74_Hangar_Rack_Standalone_1 SM_MM74_Hangar_Rack_Standalone_3 SM_MM00169-Hangin_Clothes_Row SM_MM00169-Hangin_Clothes_Row_02
        SM_MM00169-Tshirt_Pile_01 SM_MM00169-Tshirt_Pile_02 SM_MM00169-Pants_Pile_01 SM_MM00169_Clothing_Stack_01 SM_MM98_Modular_Shop_Counters_Straight
        SM_MM98_Modular_Shop_Counters_Glass_Straight SM_MM00099_Cash_Register SM_MM00145_Long_Table SM_MM79_Glass_Case_Square SM_MM00144_Ceilling_Lights_3m
        SM_MM00167_Urban_Hill_Clothing SM_MM00157-Backwall_Frame_Long SM_MM101_Loby_Chairs_Double_Straight SM_MM75_Modular_Shelf_Straight_two_side
        SM_MM74_Hangar_Rack_Box_4 SM_MM79_Glass_Case_Tall""",
    "/Game/NPC_Old_gangster/Mesh/": "SM_UE4_NPC_Old_gangster_Cleaver SM_UE4_NPC_Old_gangster_Baseball_bat",
}


def measure(mesh, path):
    box = mesh.get_bounding_box()
    return {"path": path, "min": [round(v, 1) for v in box.min.to_tuple()], "max": [round(v, 1) for v in box.max.to_tuple()],
            "tris": mesh.get_num_triangles(0), "nanite": mesh.get_editor_property("nanite_settings").enabled,
            "materials": [m.material_interface.get_path_name() if m.material_interface else None for m in mesh.static_materials]}


report, missing = {"props": {}, "cars": {}}, []
for folder, names in WANTED.items():
    found = {str(a.asset_name): a for a in registry.get_assets_by_path(folder.rstrip("/"), True)
             if str(a.asset_class_path.asset_name) == "StaticMesh"}
    for name in names.split():
        if name in found:
            report["props"].setdefault(name, measure(found[name].get_asset(), str(found[name].package_name)))
        else:
            missing.append(name)

actors = u.get_editor_subsystem(u.EditorActorSubsystem)
for name in ("BP_MM00582-Civilian_Car_02", "BP_MM00588-Civilian_Car_01", "BP_MM00588-Civilian_TAXI", "BP_MM00589-Civilian_Car_03",
             "BP_MM00598-Bus_01", "BP_MM00617-Police_Car"):
    actor = actors.spawn_actor_from_class(u.EditorAssetLibrary.load_blueprint_class("/Game/Vehicles_Vol1/Blueprints/" + name), u.Vector())
    parts, low, high = [], [1e9] * 3, [-1e9] * 3
    for c in actor.get_components_by_class(u.StaticMeshComponent):
        mesh = c.static_mesh
        if not mesh or not c.get_editor_property("visible"):
            continue
        t = c.get_world_transform()
        r = t.rotation.rotator()
        box = mesh.get_bounding_box()
        for x in (box.min.x, box.max.x):
            for y in (box.min.y, box.max.y):
                for z in (box.min.z, box.max.z):
                    p = t.transform_location(u.Vector(x, y, z)).to_tuple()
                    low, high = [min(a, b) for a, b in zip(low, p)], [max(a, b) for a, b in zip(high, p)]
        parts.append({"mesh": mesh.get_path_name(), "at": [round(v, 2) for v in t.translation.to_tuple()],
                      "turn": [round(r.roll, 3), round(r.pitch, 3), round(r.yaw, 3)], "scale": [round(v, 4) for v in t.scale3d.to_tuple()],
                      "tris": mesh.get_num_triangles(0), "nanite": mesh.get_editor_property("nanite_settings").enabled,
                      "materials": [c.get_material(i).get_path_name() if c.get_material(i) else None for i in range(c.get_num_materials())]})
    report["cars"][name] = {"min": [round(v) for v in low], "max": [round(v) for v in high], "parts": parts}
    actor.destroy_actor()

(saved / "props.json").write_text(json.dumps(report, indent=1))
u.log(f"props done: {len(report['props'])} props, {len(report['cars'])} cars, missing {missing}")
