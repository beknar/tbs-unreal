"""Write the wall families of seattle_layout.py to Saved/families.json, for make_seeds.py."""
import json
from pathlib import Path

from seattle_layout import FAMILIES

repo = Path(__file__).resolve().parent.parent
rows = {name: {k: getattr(f, k) for k in ("ground", "upper", "base", "base_corner", "rows", "corner", "trim", "trim_corner", "middle", "post", "blue")} for name, f in FAMILIES.items()}
(repo / "Saved/families.json").write_text(json.dumps(rows, indent=1))
print(f"{len(rows)} families")
