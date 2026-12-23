"""Editor commandlet: make the packs' effects shine by daylight.

    pipeline/editor_script.ps1 pipeline/bright_effects.py

The packs were made for scenes where white is 1. Under our sun it is thousands, so their fire and lightning came out black.
Each material that glows now divides by the camera's exposure first, and looks as its maker meant at any time of day.
This changes our copies in Content, which git ignores. Run it again after copy_packs.py; it skips what is done.
Findings go to Saved/bright.json.
"""
import json
import sys
from pathlib import Path

import unreal as u

sys.path.insert(0, str(Path(__file__).resolve().parent))
import tbs_effects

lib, edit = u.EditorAssetLibrary, u.MaterialEditingLibrary
registry = u.AssetRegistryHelpers.get_asset_registry()
registry.search_all_assets(True)
hard = u.AssetRegistryDependencyOptions(include_soft_package_references=False, include_hard_package_references=True)
seen, bases, queue = set(), {}, [str(a.package_name) for a in tbs_effects.systems(registry).values()]
while queue:
    package = queue.pop()
    if package in seen or not package.startswith("/Game/"):
        continue
    seen.add(package)
    for data in registry.get_assets_by_package_name(package):
        if str(data.asset_class_path.asset_name) == "Material":
            bases[package] = data
    queue += [str(d) for d in registry.get_dependencies(package, hard) or []]

GLOW = u.MaterialProperty.MP_EMISSIVE_COLOR
report = {"done": [], "before": [], "dark": [], "odd": []}
for package, data in sorted(bases.items()):
    material = data.get_asset()
    if material.get_editor_property("use_material_attributes"):
        report["odd"].append(package)
        continue
    source = edit.get_material_property_input_node(material, GLOW)
    if not source:
        report["dark"].append(package)
        continue
    if isinstance(source, u.MaterialExpressionEyeAdaptationInverse):
        report["before"].append(package)
        continue
    pin = edit.get_material_property_input_node_output_name(material, GLOW)
    node = edit.create_material_expression(material, u.MaterialExpressionEyeAdaptationInverse, -220, -120)
    if not edit.connect_material_expressions(source, pin, node, "") or not edit.connect_material_property(node, "", GLOW):
        raise RuntimeError(f"cannot reconnect {package}")
    # How much of the exposure to take out: all of it.
    whole = edit.create_material_expression(material, u.MaterialExpressionConstant, -420, 0)
    whole.set_editor_property("r", 1)
    names = [str(n) for n in edit.get_material_expression_input_names(node)]
    if not edit.connect_material_expressions(whole, "", node, names[-1]):
        raise RuntimeError(f"no way to set the share in {package}: {names}")
    edit.recompile_material(material)
    lib.save_loaded_asset(material)
    report["done"].append(package)
(Path(u.Paths.convert_relative_path_to_full(u.Paths.project_saved_dir())) / "bright.json").write_text(json.dumps(report, indent=1))
u.log("bright: " + ", ".join(f"{len(v)} {k}" for k, v in report.items()))
