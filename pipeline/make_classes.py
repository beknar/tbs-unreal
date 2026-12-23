"""Editor commandlet: the Mage, the Martial Artist and the Medic, with every clip they move and fight with.

Run after make_characters.py, which does the same for the Soldier, and stand_medic.py, which writes Saved/medic.glb. The Medic
is imported and rigged first. Also makes the crouch that townspeople hide in. Everything goes to /Game/Derived, which git ignores. Findings go to Saved/classes.json.

    pipeline/editor_script.ps1 pipeline/make_classes.py
"""
import json
from pathlib import Path

import unreal as u

lib = u.EditorAssetLibrary
tools = u.AssetToolsHelpers.get_asset_tools()
saved = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_saved_dir()))
registry = u.AssetRegistryHelpers.get_asset_registry()
registry.search_all_assets(True)
SIDE, POSE, WORLD = u.RetargetSourceOrTarget, u.AnimPoseExtensions, u.AnimPoseSpaces.WORLD
ANIMS, DERIVED = "/Game/Characters/Mannequins/Anims/", "/Game/Derived/"
QUINN = u.load_asset("/Game/Characters/Mannequins/Meshes/SKM_Quinn_Simple")
WAYS = ("Fwd", "Bwd", "Left", "Right")
GLB = saved / "medic.glb"
FRESH = not lib.does_asset_exist(DERIVED + "Medic/SK_Medic") or lib.get_metadata_tag(u.load_asset(DERIVED + "Medic/SK_Medic"), "TBSData") != str(GLB.stat().st_size)
report = {}


def weapon(w):
    return ([f"{w}/{p}" for p in (f"MF_{w}_Idle_ADS", f"MM_{w}_Fire", f"MM_{w}_Reload")] + [f"{w}/Jump/MM_{w}_Jump_Fall_Loop"]
            + [f"{w}/{g}/MF_{w}_{g}_{d}" for g in ("Walk", "Jog") for d in WAYS])


COMMON = weapon("Pistol") + ["Rifle/HitReact/MM_HitReact_Front_Lgt_01", "Death/MM_Death_Back_01"]
UNARMED = ["Unarmed/MM_Idle", "Unarmed/Jump/MM_Fall_Loop"] + [f"Unarmed/{g}/MF_Unarmed_{g}_{d}" for g in ("Walk", "Jog") for d in WAYS]


def import_medic():
    """Her mesh, skeleton and texture. The clips in the file are left out: they have no sideways steps."""
    folder = DERIVED + "Medic"
    if lib.does_directory_exist(folder):
        lib.delete_directory(folder)              # all of it is made by this script
    pipe = f"{folder}/PL_Medic"
    if not lib.does_asset_exist(pipe):
        lib.duplicate_asset("/Interchange/Pipelines/DefaultAssetsPipeline", pipe)
    settings = u.load_asset(pipe)
    settings.animation_pipeline.set_editor_property("import_animations", False)
    settings.common_meshes_properties.set_editor_property("recompute_normals", False)
    lib.save_loaded_asset(settings)
    before = {str(a.package_name) for a in registry.get_assets_by_path(folder, True)}
    asked = u.ImportAssetParameters()
    asked.set_editor_property("is_automated", True)
    asked.set_editor_property("replace_existing", True)
    asked.set_editor_property("override_pipelines", [u.SoftObjectPath(f"{pipe}.PL_Medic")])
    manager = u.InterchangeManager.get_interchange_manager_scripted()
    manager.import_asset(folder, u.InterchangeManager.create_source_data(str(GLB)), asked)
    found = [a for a in registry.get_assets_by_path(folder, True) if str(a.package_name) not in before]
    report["medic_import"] = [f"{a.asset_class_path.asset_name} {a.package_name}" for a in found]
    meshes = [a for a in registry.get_assets_by_path(folder, True) if str(a.asset_class_path.asset_name) == "SkeletalMesh"]
    if len(meshes) != 1:
        raise RuntimeError(f"the Medic came in as {len(meshes)} meshes: {report['medic_import']}")
    lib.save_directory(folder, False, True)
    if str(meshes[0].package_name) != folder + "/SK_Medic":
        lib.rename_asset(str(meshes[0].package_name), folder + "/SK_Medic")
    mesh = u.load_asset(folder + "/SK_Medic")
    lib.set_metadata_tag(mesh, "TBSData", str(GLB.stat().st_size))
    lib.save_loaded_asset(mesh)
    return mesh


def automatic_rig(mesh, folder, name):
    if lib.does_asset_exist(f"{folder}/IK_{name}"):
        lib.delete_asset(f"{folder}/IK_{name}")
    rig = tools.create_asset(f"IK_{name}", folder, u.IKRigDefinition, u.IKRigDefinitionFactory())
    bones = u.IKRigController.get_controller(rig)
    bones.set_skeletal_mesh(mesh)
    if not bones.apply_auto_generated_retarget_definition():
        raise RuntimeError(f"no automatic rig for {name}")
    bones.apply_auto_fbik()
    lib.save_loaded_asset(rig)
    return rig


def retargeter(mesh, folder, name, source=None, source_mesh=None, rig=None):
    """From the mannequin to a body with much the same bones, matched up by Unreal itself."""
    path = f"{folder}/RTG_To_{name}"
    if lib.does_asset_exist(path):
        lib.delete_asset(path)
    source = source or u.load_asset("/Game/Fig4/Locomotion/Rigs/IK_Quinn_Auto")
    source_mesh = source_mesh or QUINN
    rig = rig or automatic_rig(mesh, folder, name)
    made = tools.create_asset(f"RTG_To_{name}", folder, u.IKRetargeter, u.IKRetargetFactory())
    c = u.IKRetargeterController.get_controller(made)
    c.add_default_ops()
    for side, r, m in ((SIDE.SOURCE, source, source_mesh), (SIDE.TARGET, rig, mesh)):
        c.set_ik_rig(side, r)
        c.set_preview_mesh(side, m)
        c.assign_ik_rig_to_all_ops(side, r)
    c.auto_map_chains(u.AutoMapChainType.FUZZY, True)
    root = c.get_op_controller(c.get_index_of_op_by_name("Root Motion"))
    root.set_source_root_bone("root")
    root.set_target_root_bone("root")
    root.set_target_pelvis_bone("pelvis")
    c.auto_align_all_bones(SIDE.TARGET)
    lib.save_loaded_asset(made)
    return made


def stay_put(path):
    clip = u.load_asset(path)
    clip.set_editor_property("enable_root_motion", False)
    clip.set_editor_property("force_root_lock", True)
    clip.set_editor_property("root_motion_root_lock", u.RootMotionRootLock.REF_POSE)
    lib.save_loaded_asset(clip)
    return clip


def retarget(mesh, how, clips, folder, source=QUINN):
    job = u.IKRetargetBatchOperationInputs()
    for key, value in {"assets_to_retarget": [lib.find_asset_data(c if c.startswith("/") else ANIMS + c) for c in clips], "source_mesh": source, "target_mesh": mesh,
                       "ik_retarget_asset": how, "suffix": "", "target_path": folder, "include_referenced_assets": False, "overwrite_existing_files": True}.items():
        job.set_editor_property(key, value)
    made = [str(a.package_name) for a in u.IKRetargetBatchOperation.run_batch_retarget(job)]
    if len(made) != len(clips):
        raise RuntimeError(f"{folder}: {len(made)} of {len(clips)} clips were retargeted")
    for path in made:
        stay_put(path)


def bones_at(clip, mesh, time=0.1):
    options = u.AnimPoseEvaluationOptions()
    options.set_editor_property("optional_skeletal_mesh", mesh)
    pose = POSE.get_anim_pose_at_time(clip, time, options)
    return {n: [round(v, 1) for v in POSE.get_bone_pose(pose, n, WORLD).translation.to_tuple()] for n in ("head", "hand_r", "hand_l", "ball_l", "ball_r", "pelvis")}


JRPG = "/Game/JRPG/"
CLASSES = {
    "Mage": (JRPG + "Character/SK_JRPG_Caster", JRPG + "Rigs/RTG_Quinn_To_JRPG_Caster", COMMON),
    "Martial": (JRPG + "Character/SK_JRPG_MartialArtist", JRPG + "Rigs/RTG_Quinn_To_JRPG_MartialArtist", COMMON),
    "Medic": (None, None, COMMON + weapon("Rifle") + UNARMED),
}
for name, (path, rig, clips) in CLASSES.items():
    folder = DERIVED + name
    mesh = u.load_asset(path) if path else import_medic() if FRESH else u.load_asset(folder + "/SK_Medic")
    retarget(mesh, u.load_asset(rig) if rig else retargeter(mesh, folder, name), clips, folder)
    bounds = mesh.get_bounds()
    report[name] = {"origin": [round(v, 1) for v in bounds.origin.to_tuple()], "extent": [round(v, 1) for v in bounds.box_extent.to_tuple()],
                    "materials": [m.material_interface.get_path_name() if m.material_interface else None for m in mesh.materials],
                    "poses": {c.split("/")[-1]: bones_at(u.load_asset(f"{folder}/{c.split('/')[-1]}"), mesh) for c in clips if "Idle" in c or "Jog_Fwd" in c}}
    u.log(f"classes: {name} has {len(clips)} clips")

# The Medic borrows the Mage's gestures for her own three powers.
caster, medic, folder = u.load_asset(JRPG + "Character/SK_JRPG_Caster"), u.load_asset(DERIVED + "Medic/SK_Medic"), DERIVED + "Medic"
retarget(medic, retargeter(medic, folder, "Medic_Cast", automatic_rig(caster, folder, "Caster"), caster, u.load_asset(folder + "/IK_Medic")),
         [f"{JRPG}CasterAnims/AS_Caster_Cast{n}" for n in (1, 2, 3)], folder, caster)
report["medic_cast"] = {n: bones_at(u.load_asset(f"{folder}/AS_Caster_Cast{n}"), medic, 0.5) for n in (1, 2, 3)}

# A crouch for the mannequin, which the townspeople share. The only one we have was made for another figure.
CROUCH = "/Game/NobleBoyArthur/Animations/AS_Crouch_Idle_Loop"
boys = [a.get_asset() for a in registry.get_assets_by_path("/Game/NobleBoyArthur", True) if str(a.asset_class_path.asset_name) == "SkeletalMesh"]
boy = max(boys, key=lambda m: m.get_bounds().box_extent.z)
manny, folder = u.load_asset("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple"), DERIVED + "People"
retarget(manny, retargeter(manny, folder, "Manny", automatic_rig(boy, folder, "Boy"), boy), [CROUCH], folder, boy)
report["crouch"] = {"from": boy.get_path_name(), "source": bones_at(u.load_asset(CROUCH), boy), "made": bones_at(u.load_asset(folder + "/AS_Crouch_Idle_Loop"), manny)}

# Their own moves are not for walking anywhere: the game carries the body.
for own in ("Caster", "MartialArtist"):
    for a in registry.get_assets_by_path(f"{JRPG}{own}Anims", True):
        if str(a.asset_class_path.asset_name) == "AnimSequence":
            clip = stay_put(str(a.package_name))
            report.setdefault("own", {})[str(a.asset_name)] = round(u.AnimationLibrary.get_sequence_length(clip), 2)
(saved / "classes.json").write_text(json.dumps(report, indent=1))
u.log("classes done")
