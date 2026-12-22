"""Editor commandlet: list every asset that something in the project needs but that is not on disk."""
import json
from collections import defaultdict
from pathlib import Path

import unreal as u

registry = u.AssetRegistryHelpers.get_asset_registry()
registry.search_all_assets(True)
options = u.AssetRegistryDependencyOptions(include_soft_package_references=False, include_hard_package_references=True,
                                           include_searchable_names=False, include_soft_management_references=False, include_hard_management_references=False)
have = {str(a.package_name) for a in registry.get_assets_by_path("/Game", recursive=True)}
missing = defaultdict(list)
for name in sorted(have):
    for need in registry.get_dependencies(name, options) or ():
        if str(need).startswith("/Game/") and str(need) not in have:
            missing[str(need)].append(name)
# What our own maps and assets lead to matters most.
used, queue = set(), [n for n in have if n.startswith(("/Game/TBS/", "/Game/Derived/"))]
while queue:
    name = queue.pop()
    if name not in used:
        used.add(name)
        queue += [str(d) for d in registry.get_dependencies(name, options) or () if str(d).startswith("/Game/")]
out = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_saved_dir())) / "missing.json"
out.write_text(json.dumps(missing, indent=1))
u.log(f"references: {len(have)} packages, {len(missing)} missing, {sum(m in used for m in missing)} of those reachable from our maps")
for need, by in sorted(missing.items()):
    u.log(f"references: {need} needed by {len(by)}, such as {by[0]}{' (USED)' if need in used else ''}")
