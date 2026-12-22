"""Editor commandlet: make L_Seeds, the map in which the classic district and every typed seed grow when it opens.

It holds the sky, the start and the lookups. The game lays the streets and buildings itself, from the pieces listed here.
Run after make_seattle.py, whose distant buildings stand on this city's horizon.
"""
import importlib
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import unreal as u

import seattle_edge
import tbs_data as d
import tbs_editor as ed

importlib.reload(ed)
importlib.reload(d)
city = json.loads((d.saved / "seattle.json").read_text())
families = json.loads((d.saved / "families.json").read_text())
FIELD = 160000          # half the width of the ground, in centimetres

corners = [(-FIELD, -FIELD, 0), (FIELD, -FIELD, 0), (FIELD, FIELD, 0), (-FIELD, FIELD, 0)]
field = d.build("Asphalt", {"material": "asphalt", "v": corners, "t": [0, 1, 2, 0, 2, 3], "uv": [(x / 100, y / 100) for x, y, _ in corners]}, folder="Seeds")


class Shape:
    """What seattle_edge fills in."""
    v, t, uv = [], [], []


# Land under everything, a little lower than the street, that rises into hills all round.
Shape.v, Shape.t, Shape.uv = [(x * 1.8, y * 1.8, -30) for x, y, _ in corners], [0, 1, 2, 0, 2, 3], [(x / 100, y / 100) for x, y, _ in corners]
seattle_edge.hills(Shape)
horizon = d.build("Horizon", {"material": "hill", "v": Shape.v, "t": Shape.t, "uv": Shape.uv}, collide=False, folder="Seeds")
d.save_meshes()
d.sky(False)
shop, tower = city["rooms"]["shop"], city["rooms"]["tower"]
data = d.lookups({**tower, "leaf": shop["leaf"]})


def piece(name):
    return d.kit[name].get_asset() if name else None


looks = []
for name, f in families.items():
    row = []
    for names in f["rows"]:
        one = u.TBSRow()
        one.set_editor_property("pieces", [piece(n) for n in names])
        row.append(one)
    look = u.TBSFamily()
    middle = f["middle"] or [None, None]
    for key, value in {"id": name, "ground": f["ground"], "upper": f["upper"], "base": piece(f["base"]), "base_corner": piece(f["base_corner"]), "rows": row,
                       "corner": piece(f["corner"]), "trim": piece(f["trim"]), "trim_corner": piece(f["trim_corner"]), "middle": piece(middle[0]),
                       "middle_corner": piece(middle[1]), "post": f["post"], "blue": f["blue"]}.items():
        look.set_editor_property(key, value)
    looks.append(look)

things = {name: d.load(d.props["props"][path]["path"]) for name, path in {**d.STREET, "hydrant": "SM_MM00281_Fire_Hydrant", "stop": "SM_MM00274_Bus_Stop_fbx"}.items()}
things |= {"tree1": d.tree(d.TREES[0]), "tree2": d.tree(d.TREES[1]), "asphalt": field, "horizon": horizon, "roof_unit": piece("SM_MM00571_Rooftop_Air_Ventilation_System"),
           "roof_unit2": piece("SM_MM00570_Rooftop_Air_Ventilation_System"), "roof_tank": piece("SM_MM00576_Rooftop_Water_Tank")}

cars = []
for index in range(len(d.CARS)):
    parts = list(d.car(index * 3))          # every third, so the police car gets its turn
    one = u.TBSCar()
    one.set_editor_property("parts", [d.load(path.split(".")[0]) for path, _ in parts])
    one.set_editor_property("places", [local for _, local in parts])
    cars.append(one)

tall = sorted((b for b in city["buildings"] if b["roof"] > 45 and not b["own"]), key=lambda b: b["id"])
skyline = [d.load(f"{d.DERIVED}Seattle/SM_Far_{b['id']}") for b in tall[::max(1, len(tall) // 24)]]
# Low buildings that stand square to the compass and fit a quarter of a block.
low = []
for b in sorted(city["buildings"], key=lambda b: b["id"]):
    points = [p for p in city["meshes"]["Far_" + b["id"]]["v"]]
    reach = max(max(abs(p[0]), abs(p[1])) for p in points) / 100
    if 6 < b["roof"] < 30 and 8 < reach < 17.5 and min(b["turn"] % 90, 90 - b["turn"] % 90) < 4:
        low.append(b["id"])
suburb = [d.load(f"{d.DERIVED}Seattle/SM_Far_{i}") for i in low[::max(1, len(low) // 40)]]

looks_by_name = dict(data.get_editor_property("materials"))
looks_by_name |= {k: d.SURFACES[k] for k in ("pavement", "kerb", "grass", "water", "yellow", "roof", "carpet", "marble", "ceiling")}
looks_by_name |= {"paint": d.SURFACES["white"], "tactile": d.paint("Tactile", (0.5, 0.33, 0.1), 0.8), **d.BLUE}
for key, value in {"seeded": True, "mapped": False, "edge": 512, "place_name": "CENTRAL DISTRICT", "families": looks, "kit": things, "cars": cars, "skyline": skyline, "suburb": suburb,
                   "materials": looks_by_name}.items():
    data.set_editor_property(key, value)

for start in ed.actors.get_all_level_actors():
    if isinstance(start, u.PlayerStart):
        start.set_actor_location_and_rotation(u.Vector(0, 1100, 15 + 92), u.Rotator(roll=0, pitch=0, yaw=-90), False, False)


def person(name, x, y, z, yaw, mode="stand", pitch=0):
    actor = ed.place(u.TargetPoint, x, y, z + 91, pitch, yaw)
    actor.set_editor_property("tags", ["TBSPerf", name, mode])


person("0_warm", 0, 1100, 0, 90)
person("1_start", 0, 1100, 0, -90)
person("2_corner", 1500, 9000, 15, -50)
person("3_sprint", 300, 9000, 0, -90, "sprint")
person("4_fight", 0, 1100, 15, -90, "fight")
ed.view("5_above", -26000, 30000, 16000, -24, -50)
if not u.TBSTools.build_paths(u.Vector(0, 0, 200), u.Vector(13000, 13000, 700), True):
    raise RuntimeError("no navigation mesh")
ed.save("L_Seeds")
u.log(f"city: seeds done: {len(looks)} wall families, {len(things)} things, {len(cars)} cars, {len(skyline)} towers and {len(suburb)} low buildings for the horizon")
