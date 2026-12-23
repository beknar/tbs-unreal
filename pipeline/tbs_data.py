"""What every map shares: materials, meshes made from triangles, the city kit, furniture, cars, sounds and characters.
Only imports inside Unreal. Our own materials go to /Game/TBS/Materials and generated meshes to /Game/Derived.
"""
import hashlib
import json
import time
from pathlib import Path

import tbs_effects
import unreal as u

import tbs_editor as ed

saved = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_saved_dir()))
props = json.loads((saved / "props.json").read_text())
lib = u.EditorAssetLibrary
edit = u.MaterialEditingLibrary
tools = u.AssetToolsHelpers.get_asset_tools()
registry = u.AssetRegistryHelpers.get_asset_registry()
registry.search_all_assets(True)
clock = time.time()
OURS, DERIVED = "/Game/TBS/Materials/", "/Game/Derived/"


def stamp(what):
    global clock
    u.log(f"city: {what} took {time.time() - clock:.0f} s")
    clock = time.time()


def asset(folder, name):
    hits = [a for a in registry.get_assets_by_path(folder, recursive=True) if str(a.asset_name) == name]
    if not hits:
        raise RuntimeError(f"no {name} under {folder}")
    return hits[0].get_asset()


# ---------------------------------------------------------------- materials
def material(name, build, **settings):
    """Our own material. It is made again whenever the code that builds it changes."""
    path = OURS + name
    code = hashlib.md5((build.__code__.co_code + repr(build.__code__.co_consts).encode() + repr(settings).encode() + b"2")).hexdigest()
    if lib.does_asset_exist(path):
        made = u.load_asset(path)
        if lib.get_metadata_tag(made, "TBSCode") == code:
            return made
        edit.delete_all_material_expressions(made)
    else:
        made = tools.create_asset(name, OURS.rstrip("/"), u.Material, u.MaterialFactoryNew())
    # Without these a mesh falls back to the engine's grey checkerboard.
    usage = {"used_with_nanite": settings.get("blend_mode") is None, "used_with_instanced_static_meshes": True}
    for key, value in {**usage, **settings}.items():
        made.set_editor_property(key, value)
    build(made)
    edit.recompile_material(made)
    lib.set_metadata_tag(made, "TBSCode", code)
    lib.save_loaded_asset(made)
    return made


P = u.MaterialProperty


def flat(m):
    """Colour, roughness, metal and glow, with a little unevenness so large surfaces are not dead flat."""
    colour = edit.create_material_expression(m, u.MaterialExpressionVectorParameter, -700, 0)
    colour.set_editor_property("parameter_name", "Colour")
    grain = edit.create_material_expression(m, u.MaterialExpressionNoise, -900, 250)
    grain.set_editor_property("scale", 0.02)
    grain.set_editor_property("levels", 4)
    grain.set_editor_property("output_min", 0.96)
    grain.set_editor_property("output_max", 1.03)
    shade = edit.create_material_expression(m, u.MaterialExpressionMultiply, -400, 60)
    edit.connect_material_expressions(colour, "", shade, "A")
    edit.connect_material_expressions(grain, "", shade, "B")
    edit.connect_material_property(shade, "", P.MP_BASE_COLOR)
    for name, value, y, target in (("Roughness", 0.7, 300, P.MP_ROUGHNESS), ("Metallic", 0.0, 400, P.MP_METALLIC)):
        node = edit.create_material_expression(m, u.MaterialExpressionScalarParameter, -500, y)
        node.set_editor_property("parameter_name", name)
        node.set_editor_property("default_value", value)
        edit.connect_material_property(node, "", target)
    glow = edit.create_material_expression(m, u.MaterialExpressionScalarParameter, -700, 520)
    glow.set_editor_property("parameter_name", "Glow")
    light = edit.create_material_expression(m, u.MaterialExpressionMultiply, -400, 520)
    edit.connect_material_expressions(colour, "", light, "A")
    edit.connect_material_expressions(glow, "", light, "B")
    edit.connect_material_property(light, "", P.MP_EMISSIVE_COLOR)


def glass(m):
    colour = edit.create_material_expression(m, u.MaterialExpressionConstant3Vector, -500, 0)
    colour.set_editor_property("constant", u.LinearColor(0.55, 0.68, 0.72))
    edit.connect_material_property(colour, "", P.MP_BASE_COLOR)
    for value, y, target in ((0.03, 150, P.MP_ROUGHNESS), (0.12, 250, P.MP_OPACITY), (0.5, 350, P.MP_SPECULAR)):
        node = edit.create_material_expression(m, u.MaterialExpressionConstant, -500, y)
        node.set_editor_property("r", value)
        edit.connect_material_property(node, "", target)


def film(m):
    """The tint of coated office glass: it lets through this much of what lies behind."""
    colour = edit.create_material_expression(m, u.MaterialExpressionConstant3Vector, -500, 0)
    colour.set_editor_property("constant", u.LinearColor(0.62, 0.68, 0.7))          # twice, once per side of the pane
    edit.connect_material_property(colour, "", P.MP_EMISSIVE_COLOR)


FACADE = """
float2 cell = float2(uv.x / Bay, -uv.y / Storey);
float2 at = frac(cell);
float2 soft = max(fwidth(cell), 0.0001);
float2 low = float2(1 - Open.x, 1 - Open.y) * 0.5;
float2 hit = smoothstep(low - soft, low + soft, at) * (1 - smoothstep(1 - low - soft, 1 - low + soft, at));
float flatness = saturate(max(soft.x, soft.y) * 1.6 - 0.3);
float pane = lerp(hit.x * hit.y, Open.x * Open.y, flatness);
float2 id = floor(cell);
float odd = frac(sin(dot(id, float2(12.9898, 78.233))) * 43758.5453);
return float2(pane, lerp(odd, 0.5, flatness));
"""


def far(m):
    """Windows for distant blocks, worked out from the wall's own size in metres."""
    uv = edit.create_material_expression(m, u.MaterialExpressionTextureCoordinate, -1400, 0)
    custom = edit.create_material_expression(m, u.MaterialExpressionCustom, -900, 0)
    custom.set_editor_property("code", FACADE)
    custom.set_editor_property("output_type", u.CustomMaterialOutputType.CMOT_FLOAT2)
    inputs = [("uv", uv)]
    for i, (name, value) in enumerate((("Bay", 1.6), ("Storey", 3.9))):
        node = edit.create_material_expression(m, u.MaterialExpressionScalarParameter, -1400, 150 + 100 * i)
        node.set_editor_property("parameter_name", name)
        node.set_editor_property("default_value", value)
        inputs.append((name, node))
    share = edit.create_material_expression(m, u.MaterialExpressionVectorParameter, -1400, 400)
    share.set_editor_property("parameter_name", "Open")
    share.set_editor_property("default_value", u.LinearColor(0.9, 0.8, 0, 0))
    mask2 = edit.create_material_expression(m, u.MaterialExpressionComponentMask, -1150, 400)
    mask2.set_editor_property("r", True)
    mask2.set_editor_property("g", True)
    mask2.set_editor_property("b", False)
    mask2.set_editor_property("a", False)
    edit.connect_material_expressions(share, "", mask2, "")
    inputs.append(("Open", mask2))
    slots = []
    for name, _ in inputs:
        slot = u.CustomInput()
        slot.set_editor_property("input_name", name)
        slots.append(slot)
    custom.set_editor_property("inputs", slots)
    for name, node in inputs:
        edit.connect_material_expressions(node, "", custom, name)
    parts = []
    for i, (r, g) in enumerate(((True, False), (False, True))):
        mask = edit.create_material_expression(m, u.MaterialExpressionComponentMask, -650, 120 * i)
        mask.set_editor_property("r", r)
        mask.set_editor_property("g", g)
        mask.set_editor_property("b", False)
        mask.set_editor_property("a", False)
        edit.connect_material_expressions(custom, "", mask, "")
        parts.append(mask)
    wall = edit.create_material_expression(m, u.MaterialExpressionVectorParameter, -700, 300)
    wall.set_editor_property("parameter_name", "Wall")
    pane = edit.create_material_expression(m, u.MaterialExpressionVectorParameter, -700, 480)
    pane.set_editor_property("parameter_name", "Pane")
    vary = edit.create_material_expression(m, u.MaterialExpressionLinearInterpolate, -450, 560)
    vary.set_editor_property("const_a", 0.7)
    vary.set_editor_property("const_b", 1.3)
    edit.connect_material_expressions(parts[1], "", vary, "Alpha")
    shade = edit.create_material_expression(m, u.MaterialExpressionMultiply, -300, 480)
    edit.connect_material_expressions(pane, "", shade, "A")
    edit.connect_material_expressions(vary, "", shade, "B")
    for a, b, target, y in ((wall, shade, P.MP_BASE_COLOR, 200), (0.8, 0.12, P.MP_ROUGHNESS, 350), (0.0, 0.85, P.MP_METALLIC, 450)):
        mix = edit.create_material_expression(m, u.MaterialExpressionLinearInterpolate, -100, y)
        if isinstance(a, float):
            mix.set_editor_property("const_a", a)
            mix.set_editor_property("const_b", b)
        else:
            edit.connect_material_expressions(a, "", mix, "A")
            edit.connect_material_expressions(b, "", mix, "B")
        edit.connect_material_expressions(parts[0], "", mix, "Alpha")
        edit.connect_material_property(mix, "", target)


FLAT = material("M_Flat", flat)
FAR = material("M_Far", far)
CLEAR = material("M_ClearGlass", glass, blend_mode=u.BlendMode.BLEND_TRANSLUCENT, two_sided=True,
                 translucency_lighting_mode=u.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING)

FILM = material("M_WindowFilm", film, blend_mode=u.BlendMode.BLEND_MODULATE, shading_model=u.MaterialShadingModel.MSM_UNLIT)


def paint(name, colour, rough=0.7, metal=0.0, glow=0.0):
    return ed.instance("MI_" + name, FLAT, {"Roughness": rough, "Metallic": metal, "Glow": glow}, {"Colour": (*colour, 1)})


def distant(name, wall, pane, bay, storey, share):
    return ed.instance("MI_Far_" + name, FAR, {"Bay": bay, "Storey": storey}, {"Wall": (*wall, 1), "Pane": (*pane, 1), "Open": (*share, 0, 0)})


SHOPS, CITY, OFFICE = "/Game/ShopsAndRestaurants/Materials", "/Game/City/Materials", "/Game/Office_Environment/Materials"
# The pack's road is wet. This is the same road after a dry week.
DRY = ed.instance("MI_Asphalt_Dry", asset(CITY, "MI_Asphalt_Road_02"),
                  {"Water_Roughness": 0.85, "Wetness_Normal_Reduction": 0,
                   "Base_Roughness_Min": 0.7, "Base_Roughness_Max": 1, "Grunge_Roughness_Min": 0.7, "Grunge_Roughness_Max": 1})
SURFACES = {
    "asphalt": DRY, "pavement": asset(CITY, "MI_Pavement_01_WS"), "plaza": asset(CITY, "MI_MT00378-Pavement_WS"),
    "kerb": paint("Kerb", (0.36, 0.35, 0.33), 0.85), "grass": paint("Grass", (0.035, 0.075, 0.018), 0.95), "hill": paint("Hill", (0.05, 0.075, 0.045), 0.95), "water": paint("Water", (0.02, 0.05, 0.07), 0.08),
    "yellow": paint("RoadYellow", (0.72, 0.36, 0.02), 0.65), "roof": asset(CITY, "MI_Bitumen_WS"),
    "none": paint("Kerb", (0.36, 0.35, 0.33), 0.85),
    "far_glass": distant("Glass", (0.09, 0.1, 0.115), (0.14, 0.21, 0.29), 1.6, 3.9, (0.93, 0.84)),
    "far_stone": distant("Stone", (0.36, 0.33, 0.29), (0.07, 0.1, 0.13), 3.2, 3.7, (0.5, 0.55)),
    "far_brick": distant("Brick", (0.2, 0.09, 0.06), (0.06, 0.08, 0.1), 2.9, 3.6, (0.42, 0.55)),
    "far_green": distant("Green", (0.1, 0.13, 0.12), (0.1, 0.24, 0.21), 1.6, 3.9, (0.93, 0.84)),
    "concrete": asset(CITY, "MI_MT00188-Concrete_Rough_WS"), "timber": asset(OFFICE, "MI_MT00026-Clean_Brown_Wood"), "white": paint("RoadWhite", (0.62, 0.62, 0.6), 0.65),
    "card": paint("Card", (0.42, 0.27, 0.14), 0.9), "cloth_blue": paint("ClothBlue", (0.05, 0.11, 0.2), 0.95), "brick": paint("InnerBrick", (0.3, 0.12, 0.08), 0.9),
    "far_pale": distant("Pale", (0.5, 0.48, 0.44), (0.08, 0.12, 0.15), 3.8, 3.8, (0.7, 0.52)),
    "marble": asset(SHOPS, "MI_Granite_Floor_Tiles_Large_White_WS1"), "plaster": paint("Plaster", (0.62, 0.61, 0.58), 0.85),
    "ceiling": paint("Ceiling", (0.72, 0.72, 0.7), 0.9), "carpet": paint("Carpet", (0.055, 0.065, 0.08), 0.98),
    "floorwood": asset(OFFICE, "MI_MT00603_Wood_Planks"), "wood": asset(OFFICE, "MI_MT00026-Clean_Brown_Wood"),
    "zinc": paint("Zinc", (0.2, 0.23, 0.27), 0.45, 0.6), "tiles_red": paint("RoofRed", (0.27, 0.085, 0.045), 0.85), "tiles_green": paint("RoofGreen", (0.07, 0.15, 0.11), 0.6, 0.3),
    "tiles_grey": paint("RoofGrey", (0.12, 0.125, 0.135), 0.7),
    "metal": paint("DarkMetal", (0.045, 0.048, 0.052), 0.35, 0.9), "steel": paint("Steel", (0.5, 0.51, 0.52), 0.28, 1.0),
    "lamp": paint("Lamp", (1, 0.93, 0.82), 0.5, 0, 900), "panel": paint("Panel", (0.1, 0.55, 0.9), 0.3, 0, 180), "glass": CLEAR, "film": FILM,
}


def repeatable(surface):
    """The same surface, but ready for repeated pieces. Some pack materials are not, so those get a copy of ours."""
    base = surface.get_base_material()
    if base.get_editor_property("used_with_instanced_static_meshes"):
        return surface
    names = [OURS + "MC_" + base.get_name(), OURS + "MC_" + surface.get_name()]
    if lib.does_asset_exist(names[0]):
        parent = u.load_asset(names[0])
    else:
        parent = lib.duplicate_asset(base.get_path_name().split(".")[0], names[0])
        parent.set_editor_property("used_with_instanced_static_meshes", True)
        parent.set_editor_property("used_with_nanite", True)
        edit.recompile_material(parent)
        lib.save_loaded_asset(parent)
    if surface == base:
        return parent
    if lib.does_asset_exist(names[1]):
        return u.load_asset(names[1])
    made = lib.duplicate_asset(surface.get_path_name().split(".")[0], names[1])
    edit.set_material_instance_parent(made, parent)
    edit.update_material_instance(made)
    lib.save_loaded_asset(made)
    u.log(f"city: copied {surface.get_name()} for repeated pieces")
    return made


SURFACES = {key: repeatable(value) for key, value in SURFACES.items()}
GLOWS = {"glow_thug": paint("GlowThug", (0.8, 0.85, 1), 0.3, 0.5, 5), "glow_alien": paint("GlowAlien", (0.1, 1, 0.45), 0.4, 0, 900),
         "glow_monster": paint("GlowMonster", (1, 0.2, 0.03), 0.4, 0, 900), "tracer": paint("Tracer", (1, 0.6, 0.2), 0.5, 0, 1500),
         "glow_construct": paint("GlowConstruct", (1, 0.8, 0.4), 0.4, 0, 1200), "glow_drone": paint("GlowDrone", (1, 0.15, 0.1), 0.4, 0, 1200),
         "lamp_green": paint("LampGreen", (0.05, 1, 0.4), 0.4, 0, 350), "lamp_amber": paint("LampAmber", (1, 0.5, 0.04), 0.4, 0, 350), "lamp_red": paint("LampRed", (1, 0.05, 0.02), 0.4, 0, 350)}
POST = {"metal": SURFACES["metal"], "concrete": SURFACES["concrete"], "brick": SURFACES["far_brick"]}

# ---------------------------------------------------------------- meshes
SCALE = {"asphalt": 0.25, "floorwood": 0.35, "wood": 0.5}          # materials whose texture covers several metres
made_meshes, new_meshes = [], [0]


def build(name, data, nanite=True, collide=True, top=None, folder="Rooms"):
    """A static mesh from triangles, kept from last time if nothing changed. Top is for faces that look up."""
    path = f"{DERIVED}{folder}/SM_{name}"
    surface, over = SURFACES[data["material"]], SURFACES[top] if top else None
    digest = hashlib.md5(json.dumps([data["v"], data["t"], surface.get_name(), nanite, collide, 4] + ([over.get_name()] if top else [])).encode()).hexdigest()
    if lib.does_asset_exist(path):
        mesh = u.load_asset(path)
        if lib.get_metadata_tag(mesh, "TBSData") == digest:
            return mesh
    scale = SCALE.get(top or data["material"], 1)
    mesh = u.TBSTools.build_mesh(path, [u.Vector(*p) for p in data["v"]], data["t"], [u.Vector2D(a * scale, b * scale) for a, b in data["uv"]],
                                 surface, nanite, collide, over)
    if not mesh:
        raise RuntimeError("could not build " + path)
    lib.set_metadata_tag(mesh, "TBSData", digest)
    made_meshes.append(mesh)
    return mesh


def build_file(name, file, data, folder, nanite=True, collide=True):
    """The same from a file that city_layout.py wrote. Data holds its surfaces and a digest of its numbers."""
    path = f"{DERIVED}{folder}/SM_{name}"
    looks = [SURFACES[s] for s in data["surfaces"]]
    digest = hashlib.md5(json.dumps([data["hash"], [s.get_name() for s in looks], nanite, collide, 1]).encode()).hexdigest()
    if lib.does_asset_exist(path):
        mesh = u.load_asset(path)
        if lib.get_metadata_tag(mesh, "TBSData") == digest:
            return mesh
    mesh = u.TBSTools.build_mesh_file(path, str(file), looks, [SCALE.get(s, 1) for s in data["surfaces"]], nanite, collide)
    if not mesh:
        raise RuntimeError("could not build " + path)
    lib.set_metadata_tag(mesh, "TBSData", digest)
    made_meshes.append(mesh)
    return mesh


def save_meshes():
    """Write the meshes made since the last time. Returns how many."""
    if made_meshes:
        lib.save_loaded_assets(made_meshes)
    count = len(made_meshes)
    new_meshes[0] += count
    made_meshes.clear()
    return count


def count_new():
    count, new_meshes[0] = new_meshes[0], 0
    return count


def room_meshes(name, room):
    return [build(f"{name}_{key}", {**data, "material": key}, nanite=key not in ("glass", "film"), collide=key not in ("lamp", "panel", "film")) for key, data in room["meshes"].items()]


def at(x, y, z, yaw=0.0, sx=1.0, sy=1.0, sz=1.0):
    return u.Transform(u.Vector(x, y, z), u.Rotator(roll=0, pitch=0, yaw=yaw), u.Vector(sx, sy, sz))


# ---------------------------------------------------------------- the city kit
BLUE = {"MI_SM_Interior_Day_Square": u.load_asset(OURS + "MI_Glass_Blue_Rooms"), "MI_SM_Interior_Day_NoInt": u.load_asset(OURS + "MI_Glass_Blue_Plain"),
        "MI_Black_Window": u.load_asset(OURS + "MI_Glass_Blue_Solid")}
kit = {}
for a in registry.get_assets_by_path("/Game/City/Assets", recursive=True):
    if str(a.asset_class_path.asset_name) == "StaticMesh":
        kit[str(a.asset_name)] = a
CUBE = u.load_asset("/Engine/BasicShapes/Cube")


def facade(actor, name, numbers, blue):
    """Copies of a wall piece, packed as add_packed wants them. Blue swaps the pack's glass for our reflective one."""
    mesh = kit[name].get_asset()
    part = actor.add_packed(mesh, numbers, "Facade")
    for slot, entry in enumerate(mesh.static_materials if blue else ()):
        if entry.material_interface and entry.material_interface.get_name() in BLUE:
            part.set_material(slot, BLUE[entry.material_interface.get_name()])
    return part


TREES = ["/Game/Foliage_Sets/VOL45_EuropeanBeech/Meshes/SM_European_Beech_NN_01n", "/Game/Foliage_Sets/VOL45_EuropeanBeech/Meshes/SM_European_Beech_NN_01m"]


def tree(path):
    """Our copy keeps its leaf area as Nanite simplifies it. The pack's own trees go bare in the distance."""
    copy = DERIVED + "Trees/" + path.split("/")[-1]
    made = u.load_asset(copy) if lib.does_asset_exist(copy) else lib.duplicate_asset(path, copy)
    settings = made.get_editor_property("nanite_settings")
    if settings.get_editor_property("shape_preservation") != u.NaniteShapePreservation.PRESERVE_AREA:
        settings.set_editor_property("shape_preservation", u.NaniteShapePreservation.PRESERVE_AREA)
        made.set_editor_property("nanite_settings", settings)
        lib.save_loaded_asset(made)
    if u.TBSTools.set_lumen_cards(made, 0):
        lib.save_loaded_asset(made)
    return made


STREET = {"lamp": "SM_MM00284_Exterior_Light_Streetlight_fbx", "signal": "SM_MM00277_Traffic_Light_Over_Road_fbx",
          "planter": "SM_MM00354_Exterior_Planter_fbx", "bench": "SM_MM00015-Street_Bench_fbx"}
CARS = [k for k in props["cars"] if "Bus" not in k]


def car(index):
    """The parts of a parked car and where each sits. The cars point along +Y in their own space."""
    kind = CARS[(index * 7 + index // 5) % len(CARS)]
    if "Police" in kind and index % 3:
        kind = CARS[0]
    for part in props["cars"][kind]["parts"]:
        r, p, w = part["turn"]
        yield part["mesh"], u.Transform(u.Vector(*part["at"]), u.Rotator(roll=r, pitch=p, yaw=w), u.Vector(*part["scale"]))


# ---------------------------------------------------------------- the map
def own_normals(path, name):
    """Our copy of a character that keeps the normals in its file. Built from scratch they break into flat patches, which lamps show up."""
    copy = DERIVED + name
    if not lib.does_asset_exist(copy):
        lib.duplicate_asset(path, copy)
    mesh = u.load_asset(copy)
    tool = u.get_editor_subsystem(u.SkeletalMeshEditorSubsystem)
    settings = tool.get_lod_build_settings(mesh, 0)
    if settings.get_editor_property("recompute_normals"):
        settings.set_editor_property("recompute_normals", False)
        tool.set_lod_build_settings(mesh, 0, settings)
        lib.save_loaded_asset(mesh)
    return copy


def sky(partitioned):
    """An empty map with our sun, haze and exposure."""
    ed.stage(ground_z=-120, sun_pitch=-40, sun_yaw=-168, partitioned=partitioned)
    fog = next(a for a in ed.actors.get_all_level_actors() if isinstance(a, u.ExponentialHeightFog)).component
    fog.set_editor_property("fog_density", 0.0012)
    fog.set_editor_property("fog_height_falloff", 0.05)
    fog.set_editor_property("start_distance", 9000)          # keeps haze out of the rooms
    look = ed.place(u.PostProcessVolume)
    look.set_editor_property("unbound", True)
    grade = look.get_editor_property("settings")
    for key, value in {"motion_blur_amount": 0.2, "vignette_intensity": 0.3, "bloom_intensity": 0.4, "auto_exposure_bias": -0.3,
                       # Keeps the street outside a window readable from a room, the way an eye would.
                       "local_exposure_highlight_contrast_scale": 0.55, "local_exposure_shadow_contrast_scale": 0.75,
                       "auto_exposure_speed_up": 4.0, "auto_exposure_speed_down": 3.0, "auto_exposure_min_brightness": 1.0, "auto_exposure_max_brightness": 15.0}.items():
        grade.set_editor_property("override_" + key, True)
        grade.set_editor_property(key, value)
    look.set_editor_property("settings", grade)


# ---------------------------------------------------------------- furniture
SHOP, SR = "/Game/ShopsAndRestaurants/Assets/Props/", "/Game/ShopsAndRestaurants/Assets/Props/Interior/"
OE = "/Game/Office_Environment/Assets/"
FURNITURE = {
    "sofa": OE + "MM00337_Reception_Sofa_Kit/SM_MM00337_Reception_Sofa_Kit_big", "coffee": OE + "MM00337_Reception_Sofa_Kit/SM_MM00337_Reception_Sofa_Kit_table",
    "desk": OE + "MM00406_Office_Desk/SM_MM00406_Office_Desk", "monitor": OE + "MM00404_Pc_Set_Up/SM_MM00404_Pc_Set_Up_Screen", "chair": OE + "MM00043-PC_Chair/SM_MM43_PC_Chair",
    "reception": OE + "MM00336_Reception_Table_02/SM_MM00336_Reception_Table_02", "shelving": OE + "MM00395_Shelving/SM_MM00395_Shelving",
    "storage": OE + "MM00405_Storage_Shelving/SM_MM00405_Storage_Shelving", "whiteboard": OE + "MM00397_White_Board/SM_MM00397_White_Board_MM00397_White_Board_01",
    "boardroom": OE + "MM00848_Boardroom_Table/SM_MM00848_Boardroom_Table", "pot": OE + "MM00358_Interior_Planter/SM_MM00358_Interior_Planter_Square",
    "shrub": OE + "Foliage/SM_Shrub_02", "fridge": OE + "MM00483_Fridge/SM_MM00483_Fridge",
    "dining_table": SR + "Restaurant_Items/SM_MM00183_Restaurant_table_wide", "dining_chair": SR + "Restaurant_Items/SM_MM00183_Restaurant_table_chair",
    "round_table": SR + "Restaurant_Items/SM_MM00181_Round_Table", "round_chair": SR + "Restaurant_Items/SM_MM00181_Round_Table_Chair",
    "plate": SR + "Restaurant_Items/SM_MM00150_Plate_Large", "mug": SR + "Restaurant_Items/SM_MM00150_Mug", "oven": SR + "Restaurant_Items/SM_MM00153_Small_Metal_Oven",
    "coffee_machine": SR + "Restaurant_Items/SM_MM00106_Coffee_machine", "kitchen": SR + "Shops/SM_MM00146-Modular_Kitchen_2m",
    "kitchen_sink": SR + "Shops/SM_MM00146-Modular_Kitchen_2m_Sink", "vending": SR + "Generic/SM_MM00200_Drinks_Vending_Machine",
    "counter": SR + "Shops/SM_MM98_Modular_Shop_Counters_Straight", "till": SR + "Shop_Items/SM_MM00099_Cash_Register",
    "rail": SR + "Shops/SM_MM74_Hangar_Rack_Standalone_1", "clothes": SR + "Shop_Items/SM_MM00169-Hangin_Clothes_Row", "clothes2": SR + "Shop_Items/SM_MM00169-Hangin_Clothes_Row_02",
    "pants": SR + "Shop_Items/SM_MM00169-Pants_Pile_01", "stack": SR + "Shop_Items/SM_MM00169_Clothing_Stack_01", "bookrow": SR + "Shop_Items/SM_MM00112_Book_Row_01",
    "bottle": SR + "Shop_Items/SM_MM00176_Soda_Bottle", "soda": SR + "Shop_Items/SM_MM00176_Soda_Can",
    **{f"food{i}": f"{SHOP}Trash/SM_Food_Box_0{i}" for i in range(1, 7)}}


def load(path):
    found = u.load_asset(path) if lib.does_asset_exist(path) else None
    if not found:
        raise RuntimeError("missing " + path)
    return found


POSE, WORLD = u.AnimPoseExtensions, u.AnimPoseSpaces.WORLD


INSIDE = ("metal", "timber", "card", "white", "cloth_blue", "steel", "plaster", "lamp", "panel", "glass", "film", "brick", "concrete", "carpet", "marble", "floorwood", "ceiling")


def in_hand(hand, bone_at, grip, turn=None, finger=None):
    """Where a held thing sits relative to the hand, so that it points straight ahead in the aiming pose."""
    palm = bone_at if finger is None else u.MathLibrary.v_lerp(bone_at, finger, 0.75)
    rotation = turn or u.Rotator()
    place = u.Transform(palm - u.MathLibrary.greater_greater_vector_rotator(u.Vector(*grip), rotation), rotation, u.Vector(1, 1, 1))
    return place.make_relative(hand)


def bones(clip, mesh, *names):
    options = u.AnimPoseEvaluationOptions()
    options.set_editor_property("optional_skeletal_mesh", mesh)
    pose = POSE.get_anim_pose_at_time(clip, 0.1, options)
    return [POSE.get_bone_pose(pose, n, WORLD) for n in names]


def cars():
    made = []
    for index in range(len(CARS)):
        parts = list(car(index * 3))          # every third, so the police car gets its turn
        one = u.TBSCar()
        one.set_editor_property("parts", [load(path.split(".")[0]) for path, _ in parts])
        one.set_editor_property("places", [local for _, local in parts])
        made.append(one)
    return made


def lookups(rooms):
    """Fill in what the game looks up by name. Rooms holds the door leaf, the lift's leaf and its cabin."""
    leaves = {"leaf": room_meshes("Leaf", rooms["leaf"])[0], "lift_leaf": room_meshes("LiftLeaf", rooms["lift_leaf"])[0]}
    leaves |= {"cabin_" + key: mesh for key, mesh in zip(rooms["cabin"]["meshes"], room_meshes("Cabin", rooms["cabin"]))}
    save_meshes()
    AUDIO = DERIVED + "Audio"
    tasks = []
    for wav in sorted((saved / "audio").glob("*.wav")):
        old = u.load_asset(f"{AUDIO}/{wav.stem}") if lib.does_asset_exist(f"{AUDIO}/{wav.stem}") else None
        if old and lib.get_metadata_tag(old, "TBSData") == hashlib.md5(wav.read_bytes()).hexdigest():
            continue
        task = u.AssetImportTask()
        for key, value in {"filename": str(wav), "destination_path": AUDIO, "automated": True, "replace_existing": True, "save": False}.items():
            task.set_editor_property(key, value)
        tasks.append(task)
    tools.import_asset_tasks(tasks)
    sounds = {}
    for wav in sorted((saved / "audio").glob("*.wav")):
        sound = u.load_asset(f"{AUDIO}/{wav.stem}")
        sounds[wav.stem] = sound
        if any(t.get_editor_property("filename") == str(wav) for t in tasks):
            sound.set_editor_property("looping", wav.stem in ("music", "music2", "roam"))
            lib.set_metadata_tag(sound, "TBSData", hashlib.md5(wav.read_bytes()).hexdigest())
            lib.save_loaded_asset(sound)

    MANNY, JR, FIG = "/Game/Characters/Mannequins/Anims/", "/Game/JRPG/", "/Game/JRPG/Character/SK_JRPG_"
    HORNED, DRONE = "/Game/Creatures_Pack/Animations/Creature_Horned/Anim_Horned_", "/Game/Military_Drone/Animations/Drone/Anim_Military_Drone_"
    WAYS = ("Fwd", "Bwd", "Left", "Right")
    clips = {"flinch": MANNY + "Rifle/HitReact/MM_HitReact_Front_Lgt_01"}
    # Each class: the folder of its own clips, how its unarmed clips end, and the guns it carries. The Soldier's names have no prefix.
    for who, folder, unarmed, guns in (("", "Warrior3", "Warrior3", ("Rifle", "Pistol")), ("mage_", "Mage", "Caster", ("Pistol",)), ("martial_", "Martial", "MartialArtist", ("Pistol",)), ("medic_", "Medic", None, ("Rifle", "Pistol"))):
        own = f"{DERIVED}{folder}/"
        clips |= {who + "hit": own + "MM_HitReact_Front_Lgt_01", who + "death": own + "MM_Death_Back_01"}
        bare = (lambda n: f"{JR}{unarmed}Locomotion/{n}_{unarmed}") if unarmed else (lambda n: own + n)
        clips |= {who + "unarmed_idle": bare("MM_Idle"), who + "unarmed_fall": bare("MM_Fall_Loop")}
        clips |= {f"{who}unarmed_{g}_{w}".lower(): bare(f"MF_Unarmed_{g}_{w}") for g in ("Walk", "Jog") for w in WAYS}
        for w in guns:
            n = who + w.lower()
            clips |= {f"{n}_idle": f"{own}MF_{w}_Idle_ADS", f"{n}_aim": f"{own}MF_{w}_Idle_ADS", f"{n}_fire": f"{own}MM_{w}_Fire", f"{n}_reload": f"{own}MM_{w}_Reload", f"{n}_fall": f"{own}MM_{w}_Jump_Fall_Loop"}
            clips |= {f"{n}_{g}_{way}".lower(): f"{own}MF_{w}_{g}_{way}" for g in ("Walk", "Jog") for way in WAYS}
    clips |= {f"mage_cast{n}": f"{JR}CasterAnims/AS_Caster_Cast{n}" for n in (1, 2, 3)} | {f"medic_cast{n}": f"{DERIVED}Medic/AS_Caster_Cast{n}" for n in (1, 2, 3)}
    chi = JR + "MartialArtistAnims/AS_MartialArtist_"
    clips |= {f"martial_{n.lower()}": f"{chi}Chi_{n}" for n in ("AxeKick", "ChainPunch", "MeteorFist", "PiercingPalm", "RearKick", "RoundhouseKick", "SideKick", "SmashingStrike", "SpinningKick", "StraightPunch")}
    clips |= {"martial_box": chi + "Box_01", "martial_dash": chi + "Dash", "martial_roll": chi + "RollF"}
    for who, throw, death in (("thug", "MM_Attack_02", "MM_Death_Back_01"), ("alien", "MM_ChargedAttack", "MM_Death_Front_01")):
        clips |= {f"{who}_idle": MANNY + "Unarmed/MM_Idle", f"{who}_walk": MANNY + "Unarmed/Walk/MF_Unarmed_Walk_Fwd", f"{who}_run": MANNY + "Unarmed/Jog/MF_Unarmed_Jog_Fwd",
                  f"{who}_throw": f"{MANNY}Unarmed/Attack/{throw}", f"{who}_attack": MANNY + ("Unarmed/Attack/MM_Attack_01" if who == "thug" else "Unarmed/Attack/MM_Attack_03"),
                  f"{who}_death": f"{MANNY}Death/{death}"}
    clips |= {"construct_idle": MANNY + "Rifle/MF_Rifle_Idle_ADS", "construct_walk": MANNY + "Rifle/Walk/MF_Rifle_Walk_Fwd", "construct_run": MANNY + "Rifle/Jog/MF_Rifle_Jog_Fwd", "construct_throw": MANNY + "Rifle/MF_Rifle_Idle_ADS",
              "construct_attack": MANNY + "Unarmed/Attack/MM_Attack_03", "construct_death": MANNY + "Death/MM_Death_Front_01",
              "civ_idle": MANNY + "Unarmed/MM_Idle", "civ_walk": MANNY + "Unarmed/Walk/MF_Unarmed_Walk_Fwd", "civ_run": MANNY + "Unarmed/Jog/MF_Unarmed_Jog_Fwd", "civ_crouch": DERIVED + "People/AS_Crouch_Idle_Loop"}
    clips |= {"drone_idle": DRONE + "Idle", "drone_throw": DRONE + "Idle", "drone_attack": DRONE + "Idle"} | {f"drone_{w.lower()}": DRONE + "Fly_" + w for w in ("Front", "Back", "Left", "Right")}
    for key, name in {"idle": "Idle", "walk": "Walk", "run": "Run", "throw": "Attack_2", "attack": "Attack_1", "hit": "GetHit", "death": "Death"}.items():
        clips["monster_" + key] = HORNED + name
    MERC = "/Game/Sci_Fi_Mercenary_Pack/Mesh/"
    bodies = {k: load(p) for k, p in {
        "soldier": own_normals(FIG + "Warrior3", "Warrior3/SK_Hero"), "mage": own_normals(FIG + "Caster", "Mage/SK_Mage"), "martial": own_normals(FIG + "MartialArtist", "Martial/SK_Martial"), "medic": DERIVED + "Medic/SK_Medic",
        "thug": "/Game/NPC_Old_gangster/Mesh/Mesh_UE5/Full/SK_UE5_NPC_Old_gangster_Full_01", "construct": MERC + "Robot/Mesh_UE4/Full/SK_Robot_Full_01", "construct_gun": MERC + "Marauder/Mesh_Weapon/SK_Marauder_Rifle_Full",
        "drone": "/Game/Military_Drone/Mesh/SK_Military_Drone_01_Full",
        "alien": "/Game/Aliens_Warrior_Pack/Mesh/Mesh_UE4/Alien_Warrior_01/Full/SK_UE4_Alien_Warrior_01_Full_01", "monster": "/Game/Creatures_Pack/Mesh/SK_Horned",
        "rifle": "/Game/FPS_Automatic_Rifle_02/Mesh/AutoRifle/SK_AutoRifle_Full", "pistol": "/Game/FPS_Pistol_Single/Mesh/Pistol/SK_Pistol"}.items()}
    for n in range(10):
        bodies[f"civ{n}"] = load(f"/Game/NPC_Characters_Pack/Mesh/NPC_Character_0{n % 5 + 1}/Mesh_UE5/Full/SKM_NPC_Character_0{n % 5 + 1}_Full_0{n // 5 + 1}")
    physics, grips = {}, {}
    for who, folder, guns in (("soldier", "Warrior3/PA_Warrior3", ("rifle", "pistol")), ("mage", "Mage/PA_Mage", ("pistol",)), ("martial", "Martial/PA_Martial", ("pistol",)), ("medic", "Medic/PA_Medic", ("rifle", "pistol", "smg"))):
        body = DERIVED + folder
        known = lib.does_asset_exist(body)
        physics[who] = u.load_asset(body) if known else u.TBSTools.build_body(body, bodies[who])
        if not physics[who]:
            raise RuntimeError(f"the {who} has no physics bodies")
        if not known:
            lib.save_loaded_asset(physics[who])
        for gun in guns:
            aim = clips[("" if who == "soldier" else who + "_") + ("pistol_aim" if gun == "pistol" else "rifle_aim")]
            hand, finger, left, left_finger = bones(load(aim), bodies[who], "hand_r", "middle_01_r", "hand_l", "middle_01_l")
            grips[f"{who}_{gun}"] = in_hand(hand, hand.translation, {"rifle": (0, -12, 1), "pistol": (0, -4, -2), "smg": (0, -6.5, 0)}[gun], None, finger.translation)
            u.log(f"city: {who} {gun} hand {hand.translation} finger {finger.translation} left {left.translation} {left_finger.translation}")
    hand, finger = bones(load(clips["thug_idle"]), bodies["thug"], "hand_r", "middle_01_r")
    grips["cleaver"] = in_hand(hand, hand.translation, (0, 0, 0), u.Rotator(roll=-60, pitch=0, yaw=0), finger.translation)
    hand, finger = bones(load(clips["construct_idle"]), bodies["construct"], "hand_r", "middle_01_r")
    grips["construct_gun"] = in_hand(hand, hand.translation, (0, -2, -2), None, finger.translation)

    data = ed.place(u.TBSCity)
    data.set_actor_label("City data")
    cleaver = load(props["props"]["SM_UE4_NPC_Old_gangster_Cleaver"]["path"])
    for key, value in {
            "clips": {k: load(p) for k, p in clips.items()}, "bodies": bodies, "sounds": sounds, "effects": {k: a.get_asset() for k, a in tbs_effects.systems(registry).items()}, "cars": cars(),
            "meshes": {"cleaver": cleaver, "ball": u.load_asset("/Engine/BasicShapes/Sphere"), "tracer": u.load_asset("/Engine/BasicShapes/Cylinder"), "cube": CUBE, "smg": load("/Game/NPC_Old_gangster/Mesh/Gun/SM_UE4_NPC_Old_gangster_Submachine_gun"),
                       "signal_head": load("/Game/City_Assets_Kit/Assets/MM00277_Traffic_Light/SM_MM00277_Traffic_Light_Over_Road_light_fbx"), **leaves},
            "furniture": {k: load(p) for k, p in FURNITURE.items()},
            "materials": {**GLOWS, **{k: SURFACES[k] for k in INSIDE}}, "grips": grips, "physics": physics,
            "lamps": [u.Vector(420, -28, 668), u.Vector(740, -28, 668)], "lamp_step": 42.5, "lamp_size": 14.2}.items():
        data.set_editor_property(key, value)
    return data
