"""Editor commandlet: retarget the mannequin's weapon clips to Warrior3 and prepare the enemies.

The results are made from licensed packs, so they go to /Game/Derived, which git ignores.
Findings go to Saved/characters.json. Run with pipeline/editor_script.ps1.
"""
import json
from pathlib import Path

import unreal as u

lib = u.EditorAssetLibrary
saved = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_saved_dir()))
registry = u.AssetRegistryHelpers.get_asset_registry()
registry.search_all_assets(True)
report = {}

ANIMS = "/Game/Characters/Mannequins/Anims/"
WAYS = ("Fwd", "Bwd", "Left", "Right")
CLIPS = [ANIMS + f"{w}/{p}" for w, p in (
    [("Rifle", c) for c in ("MF_Rifle_Idle_ADS", "MM_Rifle_Fire", "MM_Rifle_Reload", "MM_Rifle_Equip")]
    + [("Pistol", c) for c in ("MF_Pistol_Idle_ADS", "MM_Pistol_Fire", "MM_Pistol_Reload", "MM_Pistol_Equip")]
    + [(f"{w}/{g}", f"MF_{w}_{g}_{d}") for w in ("Rifle", "Pistol") for g in ("Walk", "Jog") for d in WAYS]
    + [("Rifle/Jump", "MM_Rifle_Jump_Fall_Loop"), ("Pistol/Jump", "MM_Pistol_Jump_Fall_Loop")]
    + [("Rifle/HitReact", "MM_HitReact_Front_Lgt_01"), ("Death", "MM_Death_Back_01"), ("Death", "MM_Death_Front_01")])]
OUT = "/Game/Derived/Warrior3"
HERO = u.load_asset("/Game/JRPG/Character/SK_JRPG_Warrior3")
retargeter = u.load_asset("/Game/JRPG/Rigs/RTG_Quinn_To_JRPG_Warrior3")

job = u.IKRetargetBatchOperationInputs()
for key, value in {
        "assets_to_retarget": [lib.find_asset_data(c) for c in CLIPS],
        "source_mesh": u.load_asset("/Game/Characters/Mannequins/Meshes/SKM_Quinn_Simple"),
        "target_mesh": HERO, "ik_retarget_asset": retargeter, "suffix": "", "target_path": OUT,
        "include_referenced_assets": False, "overwrite_existing_files": True}.items():
    job.set_editor_property(key, value)
made = [str(a.package_name) for a in u.IKRetargetBatchOperation.run_batch_retarget(job)]
if len(made) != len(CLIPS):
    raise RuntimeError(f"{len(made)} of {len(CLIPS)} clips were retargeted")

POSE = u.AnimPoseExtensions
WORLD = u.AnimPoseSpaces.WORLD


def travel(clip):
    """How far the root moves in a clip, to match playback to the walking speed."""
    options = u.AnimPoseEvaluationOptions()
    length = u.AnimationLibrary.get_sequence_length(clip)
    a, b = (POSE.get_bone_pose(POSE.get_anim_pose_at_time(clip, t, options), "root", WORLD).translation for t in (0.0, length))
    return round(((b.x - a.x) ** 2 + (b.y - a.y) ** 2) ** 0.5, 1)


def describe(path):
    clip = u.load_asset(path)
    return {"length": round(u.AnimationLibrary.get_sequence_length(clip), 3), "travel": travel(clip),
            "additive": str(clip.get_editor_property("additive_anim_type")), "skeleton": clip.get_editor_property("target_skeleton").get_path_name()
            if hasattr(clip, "target_skeleton") else ""}


def stay_put(path):
    """The character's movement drives the body, so the clip must not."""
    clip = u.load_asset(path)
    clip.set_editor_property("enable_root_motion", False)
    clip.set_editor_property("force_root_lock", True)
    clip.set_editor_property("root_motion_root_lock", u.RootMotionRootLock.REF_POSE)
    lib.save_loaded_asset(clip)


report["clips"] = {}
for path in made:
    report["clips"][path.split("/")[-1]] = describe(path)
    stay_put(path)
for path in CLIPS[:1] + [c for c in CLIPS if "Jog_Fwd" in c]:
    report["clips"]["source " + path.split("/")[-1]] = describe(path)

report["meshes"] = {}
MESHES = {
    "hero": "/Game/JRPG/Character/SK_JRPG_Warrior3",
    "thug": "/Game/NPC_Old_gangster/Mesh/Mesh_UE5/Full/SK_UE5_NPC_Old_gangster_Full_01",
    "alien": "/Game/Aliens_Warrior_Pack/Mesh/Mesh_UE4/Alien_Warrior_01/Full/SK_UE4_Alien_Warrior_01_Full_01",
    "alien5": "/Game/Aliens_Warrior_Pack/Mesh/Mesh_UE5/Alien_Warrior_03/Full/SK_UE5_Alien_Warrior_03_Full_01",
    "monster": "/Game/Creatures_Pack/Mesh/SK_Horned",
    "manny": "/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple",
    "rifle1": "/Game/FPS_Automatic_Rifle_01/Mesh/Automatic_Rifle_01/SK_Automatic_Rifle_01_Basic",
    "rifle2": "/Game/FPS_Automatic_Rifle_02/Mesh/AutoRifle/SK_AutoRifle_Full",
    "pistol": "/Game/FPS_Pistol_Single/Mesh/Pistol/SK_Pistol",
}
for name, path in MESHES.items():
    mesh = u.load_asset(path)
    if not mesh:
        report["meshes"][name] = None
        continue
    bounds = mesh.get_bounds()
    actor = u.get_editor_subsystem(u.EditorActorSubsystem).spawn_actor_from_class(u.SkeletalMeshActor, u.Vector())
    part = actor.skeletal_mesh_component
    part.set_skinned_asset_and_update(mesh)
    bones = [str(part.get_bone_name(i)) for i in range(part.get_num_bones())]
    report["meshes"][name] = {
        "skeleton": mesh.get_editor_property("skeleton").get_path_name(),
        "origin": [round(v, 1) for v in bounds.origin.to_tuple()], "extent": [round(v, 1) for v in bounds.box_extent.to_tuple()],
        "materials": [str(m.material_slot_name) for m in mesh.materials], "bones": len(bones), "names": bones[:90],
        "hand_r": [round(v, 3) for v in part.get_socket_transform("hand_r", u.RelativeTransformSpace.RTS_COMPONENT).rotation.to_tuple()]
        if "hand_r" in bones else None}
    actor.destroy_actor()

report["horned"] = {str(a.asset_name): describe(str(a.package_name))
                    for a in registry.get_assets_by_path("/Game/Creatures_Pack/Animations/Creature_Horned", True)}
# Read from the registry, not the meshes: loading one of these trees builds up to 18 million triangles.
report["trees"] = {str(a.asset_name): {tag: a.get_tag_value(tag) for tag in ("ApproxSize", "Triangles", "NaniteTriangles", "NaniteEnabled", "LODs")}
                   for a in registry.get_assets_by_path("/Game/Foliage_Sets", True)
                   if str(a.asset_class_path.asset_name) == "StaticMesh"}
(saved / "characters.json").write_text(json.dumps(report, indent=1))
u.log(f"characters done: {len(made)} clips retargeted, {sum(v is None for v in report['meshes'].values())} meshes missing")
