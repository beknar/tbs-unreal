"""Helpers shared by the editor scripts that build maps. Only imports inside Unreal."""
import hashlib

import unreal as u

MAPS = "/Game/TBS/Maps/"
actors = u.get_editor_subsystem(u.EditorActorSubsystem)


def place(cls, x=0, y=0, z=0, pitch=0, yaw=0):
    return actors.spawn_actor_from_class(cls, u.Vector(x, y, z), u.Rotator(roll=0, pitch=pitch, yaw=yaw))


def view(name, x, y, z, pitch, yaw):
    """A measured viewpoint for TBSPerf."""
    actor = place(u.TargetPoint, x, y, z, pitch, yaw)
    actor.set_editor_property("tags", ["TBSPerf", name])


def ground_material():
    """A plain asphalt grey. The engine's default material stretches into noise at this size."""
    path = "/Game/TBS/Materials/M_Ground"
    if u.EditorAssetLibrary.does_asset_exist(path):
        return u.load_asset(path)
    tools = u.AssetToolsHelpers.get_asset_tools()
    material = tools.create_asset("M_Ground", "/Game/TBS/Materials", u.Material, u.MaterialFactoryNew())
    edit = u.MaterialEditingLibrary
    color = edit.create_material_expression(material, u.MaterialExpressionConstant3Vector, -300, 0)
    color.set_editor_property("constant", u.LinearColor(0.06, 0.062, 0.066))
    edit.connect_material_property(color, "", u.MaterialProperty.MP_BASE_COLOR)
    rough = edit.create_material_expression(material, u.MaterialExpressionConstant, -300, 200)
    rough.set_editor_property("r", 0.8)
    edit.connect_material_property(rough, "", u.MaterialProperty.MP_ROUGHNESS)
    edit.recompile_material(material)
    u.EditorAssetLibrary.save_loaded_asset(material)
    return material


def instance(name, parent, scalars=(), vectors=()):
    """Our own version of a pack material, so the pack's asset is never edited."""
    path = "/Game/TBS/Materials/" + name
    edit = u.MaterialEditingLibrary
    made = u.load_asset(path) if u.EditorAssetLibrary.does_asset_exist(path) else \
        u.AssetToolsHelpers.get_asset_tools().create_asset(
            name, "/Game/TBS/Materials", u.MaterialInstanceConstant, u.MaterialInstanceConstantFactoryNew())
    # Saved only when it changes, so several maps can be made at the same time.
    wanted = hashlib.md5(repr((parent.get_path_name(), sorted(dict(scalars).items()), sorted(dict(vectors).items()))).encode()).hexdigest()
    if u.EditorAssetLibrary.get_metadata_tag(made, "TBSData") == wanted:
        return made
    edit.set_material_instance_parent(made, parent)
    edit.clear_all_material_instance_parameters(made)          # values from an earlier run must not linger
    for key, value in dict(scalars).items():
        edit.set_material_instance_scalar_parameter_value(made, key, value)
    for key, value in dict(vectors).items():
        edit.set_material_instance_vector_parameter_value(made, key, u.LinearColor(*value))
    edit.update_material_instance(made)
    u.EditorAssetLibrary.set_metadata_tag(made, "TBSData", wanted)
    u.EditorAssetLibrary.save_loaded_asset(made)
    return made


def stage(ground_z=0, sun_pitch=-42, sun_yaw=35, partitioned=False):
    """A new map with sun, sky, clouds, fog and a ground plane."""
    if not u.TBSTools.new_map(partitioned):
        raise RuntimeError("no new map")
    sun = place(u.DirectionalLight, 0, 0, 3000, sun_pitch, sun_yaw)
    light = sun.get_component_by_class(u.DirectionalLightComponent)
    light.set_mobility(u.ComponentMobility.MOVABLE)
    light.set_editor_property("intensity", 75000.0)
    light.set_editor_property("atmosphere_sun_light", True)
    place(u.SkyAtmosphere)
    place(u.VolumetricCloud)
    place(u.ExponentialHeightFog)
    sky = place(u.SkyLight).get_component_by_class(u.SkyLightComponent)
    sky.set_mobility(u.ComponentMobility.MOVABLE)
    sky.set_editor_property("real_time_capture", True)
    ground = place(u.StaticMeshActor, 0, 0, ground_z)
    ground.set_actor_scale3d(u.Vector(4000, 4000, 1))
    ground.static_mesh_component.set_static_mesh(u.load_asset("/Engine/BasicShapes/Plane"))
    ground.static_mesh_component.set_material(0, ground_material())
    place(u.PlayerStart, 0, 0, 100)


def save(name):
    world = u.get_editor_subsystem(u.UnrealEditorSubsystem).get_editor_world()
    if not u.EditorLoadingAndSavingUtils.save_map(world, MAPS + name):
        raise RuntimeError("could not save " + name)
