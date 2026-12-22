"""Load the copied City glass pieces and record what they are. Changes no asset.

    pipeline\\editor_script.ps1 pipeline\\check_glass.py   ->  Saved/check_glass.json
"""
import json
from pathlib import Path

import unreal as u

registry = u.AssetRegistryHelpers.get_asset_registry()
registry.search_all_assets(True)
options = u.AssetRegistryDependencyOptions(
    include_soft_package_references=False, include_hard_package_references=True,
    include_searchable_names=False, include_soft_management_references=False,
    include_hard_management_references=False)

out = {"packages": 0, "missing": {}, "failed": [], "meshes": []}
names = sorted({str(a.package_name) for a in registry.get_assets_by_path("/Game/City", recursive=True)})
out["packages"] = len(names)
for name in names:
    for dep in registry.get_dependencies(name, options) or []:
        dep = str(dep)
        if dep.startswith("/Game/") and not u.EditorAssetLibrary.does_asset_exist(dep):
            out["missing"].setdefault(dep, []).append(name)
    asset = u.load_asset(name)
    if not asset:
        out["failed"].append(name)
    elif isinstance(asset, u.StaticMesh):
        size = asset.get_bounding_box()
        size = size.max - size.min
        out["meshes"].append({
            "name": name.rsplit("/", 1)[1],
            "metres": [round(v / 100, 2) for v in (size.x, size.y, size.z)],
            "nanite": asset.get_editor_property("nanite_settings").enabled,
            "triangles": asset.get_num_triangles(0),
            "materials": [m.material_interface.get_name() if m.material_interface else None
                          for m in asset.static_materials],
        })

path = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_saved_dir())) / "check_glass.json"
path.write_text(json.dumps(out, indent=1))
u.log(f"glass check done: {out['packages']} packages, {len(out['meshes'])} meshes, "
      f"{len(out['missing'])} missing, {len(out['failed'])} failed to load")
