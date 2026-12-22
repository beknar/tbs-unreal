"""The rooms behind the two doors that open: a clothes shop, and a tower lobby with a lift to furnished offices.

Every room is drawn in metres in its own frame. X points out through the front wall, so the inside is
at negative X; Y runs along the wall; Z is up from the room's floor. The wall's yaw turns it into place.
"""
import json
import math
from pathlib import Path

saved = Path(__file__).resolve().parent.parent / "Saved"
DEEP = 14               # front wall to back wall
DOOR, DOOR_HIGH = 2.4, 2.7
LIFT_X = -DEEP - 1.55   # middle of the lift
CABIN = 1.3             # half its inside width


class Room:
    def __init__(self, props):
        self.known, self.meshes, self.props, self.lights = props, {}, [], []

    def box(self, material, x0, x1, y0, y1, z0, z1):
        """A solid box between two corners, with UVs in metres."""
        m = self.meshes.setdefault(material, {"v": [], "t": [], "uv": []})
        x0, x1, y0, y1, z0, z1 = min(x0, x1), max(x0, x1), min(y0, y1), max(y0, y1), min(z0, z1), max(z0, z1)
        faces = (
            ((x1, y0, z0), (x1, y1, z0), (x1, y1, z1), (x1, y0, z1), lambda p: (p[1], -p[2])),
            ((x0, y1, z0), (x0, y0, z0), (x0, y0, z1), (x0, y1, z1), lambda p: (p[1], -p[2])),
            ((x1, y1, z0), (x0, y1, z0), (x0, y1, z1), (x1, y1, z1), lambda p: (p[0], -p[2])),
            ((x0, y0, z0), (x1, y0, z0), (x1, y0, z1), (x0, y0, z1), lambda p: (p[0], -p[2])),
            ((x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1), lambda p: (p[0], p[1])),
            ((x0, y1, z0), (x1, y1, z0), (x1, y0, z0), (x0, y0, z0), lambda p: (p[0], p[1])))
        for a, b, c, d, uv in faces:
            base = len(m["v"])
            for p in (a, b, c, d):
                m["v"].append([round(v * 100, 1) for v in p])
                m["uv"].append([round(v, 3) for v in uv(p)])
            m["t"] += [base, base + 1, base + 2, base, base + 2, base + 3]

    def put(self, name, x, y, yaw=0, z=0.0, scale=1.0):
        """Stand a prop with the middle of its footprint at x, y and its underside at z."""
        p = self.known[name]
        cx, cy = (p["min"][0] + p["max"][0]) / 2, (p["min"][1] + p["max"][1]) / 2
        a = math.radians(yaw)
        self.props.append((p["path"], x * 100 - scale * (cx * math.cos(a) - cy * math.sin(a)),
                           y * 100 - scale * (cx * math.sin(a) + cy * math.cos(a)), z * 100 - scale * p["min"][2], yaw, scale))

    def top(self, name):
        return self.known[name]["max"][2] / 100

    def lamp(self, x, y, z, long, wide, strength, reach=9):
        """A lit panel under a ceiling at z, long along X, and the light it gives."""
        self.box("lamp", x - long / 2, x + long / 2, y - wide / 2, y + wide / 2, z - 0.04, z)
        self.lights.append((x * 100, y * 100, z * 100 - 5, long * 100, wide * 100, strength, reach * 100))

    def shell(self, half, high, floor, wall, ceiling, opening=None):
        """Floor, ceiling and three walls. The front is left to the caller."""
        self.box(floor, -DEEP, 0.0, -half, half, -0.2, 0.0)
        self.box(ceiling, -DEEP, -0.05, -half, half, high, high + 0.15)
        for side in (-1, 1):
            self.box(wall, -DEEP, -0.05, side * half, side * (half - 0.2), 0, high)
        back = (-DEEP - 0.2, -DEEP)
        if opening:
            w, h = opening
            self.box(wall, *back, -half, -w / 2, 0, high)
            self.box(wall, *back, w / 2, half, 0, high)
            self.box(wall, *back, -w / 2, w / 2, h, high)
        else:
            self.box(wall, *back, -half, half, 0, high)

    def entrance(self, wide, high):
        """The street door's surround: a glazed front four metres wide with the opening in the middle."""
        for side in (-1, 1):
            self.box("metal", -0.12, 0.08, side * DOOR / 2, side * (DOOR / 2 + 0.1), 0, high)
            self.box("metal", -0.12, 0.08, side * (wide / 2 - 0.08), side * wide / 2, 0, high)
            self.box("glass", -0.03, 0.0, side * (DOOR / 2 + 0.1), side * (wide / 2 - 0.08), 0.1, high)
            self.box("metal", -0.12, 0.08, side * (DOOR / 2 + 0.1), side * (wide / 2 - 0.08), 0, 0.1)
        self.box("metal", -0.14, 0.1, -wide / 2, wide / 2, DOOR_HIGH, DOOR_HIGH + 0.14)
        self.box("glass", -0.03, 0.0, -wide / 2, wide / 2, DOOR_HIGH + 0.14, high)

    def leaf(self, wide, high, glass=True):
        """One sliding door leaf, centred on its own origin."""
        h = wide / 2
        if not glass:
            self.box("steel", -0.03, 0.03, -h, h, 0, high)
            return
        self.box("glass", -0.01, 0.01, -h + 0.06, h - 0.06, 0.1, high - 0.08)
        for side in (-1, 1):
            self.box("metal", -0.03, 0.03, side * h, side * (h - 0.06), 0, high)
        self.box("metal", -0.03, 0.03, -h, h, 0, 0.1)
        self.box("metal", -0.03, 0.03, -h, h, high - 0.08, high)

    def data(self):
        return {"meshes": self.meshes, "props": self.props, "lights": self.lights}


def lobby(props, half, wide, high):
    r = Room(props)
    r.shell(half, high, "marble", "plaster", "ceiling", (1.6, 2.4))
    r.entrance(wide, high + 0.3)
    r.box("wood", -DEEP, -DEEP + 0.06, -half + 0.2, -0.95, 0, high)
    r.box("wood", -DEEP, -DEEP + 0.06, 0.95, half - 0.2, 0, high)
    r.box("steel", -DEEP, -DEEP + 0.09, -0.95, -0.8, 0, 2.55)
    r.box("steel", -DEEP, -DEEP + 0.09, 0.8, 0.95, 0, 2.55)
    r.box("steel", -DEEP, -DEEP + 0.09, -0.95, 0.95, 2.4, 2.55)
    r.put("SM_MM00336_Reception_Table_02", -9.4, -5.6, 90)
    r.put("SM_MM43_PC_Chair", -11.0, -5.6, 0)
    r.put("SM_MM00500_Laptop", -9.6, -5.6, 90, 0.95)
    for y in (4.6, 8.6):
        r.put("SM_MM00337_Reception_Sofa_Kit_big", -4.2, y, 90)
        r.put("SM_MM00337_Reception_Sofa_Kit_table", -5.6, y, 90)
        r.put("SM_MM00337_Reception_Sofa_Kit_big", -7.0, y, -90)
    for x, y in ((-1.6, half - 1.8), (-1.6, -half + 1.8), (-12.6, half - 1.6), (-12.6, 3.0), (-12.6, -3.0)):
        r.put("SM_MM00132-Indoor_Palm_02", x, y, 37 * y, 0, 0.75)
    r.put("SM_MM101_Loby_Chairs_Double_Straight", -4.6, -9.2, 90)
    for y in (-9, -3, 3, 9):
        for x in (-3.5, -9.5):
            r.lamp(x, y, high, 1.8, 0.24, 130000, 14)
    return r


def office(props, half, wide, high):
    r = Room(props)
    r.shell(half, high, "carpet", "plaster", "ceiling", (1.6, 2.4))
    # The real window wall, seen from inside while the pack's wall is hidden on this floor.
    n = round(2 * half / wide) * 2
    step = 2 * half / n
    for i in range(n + 1):
        y = -half + i * step
        r.box("metal", -0.22, -0.02, y - 0.04, y + 0.04, 0, high)
    r.box("metal", -0.22, -0.02, -half, half, 0, 0.12)
    r.box("metal", -0.22, -0.02, -half, half, high - 0.1, high)
    r.box("glass", -0.13, -0.11, -half, half, 0.12, high - 0.1)
    r.box("film", -0.10, -0.095, -half, half, 0.12, high - 0.1)
    for side in (-1, 1):
        r.box("steel", -DEEP, -DEEP + 0.05, side * 0.8, side * 0.95, 0, 2.55)
    desk = r.top("SM_MM00406_Office_Desk") + 0.01     # the model starts 1.3 cm below its origin
    for row, x in enumerate((-3.4, -7.4)):
        for k in range(4):
            y = -half + 3.2 + k * 2.9
            if y > half - 9:
                continue
            for face in (-1, 1):
                dx = x + face * 1.0
                r.put("SM_MM00406_Office_Desk", dx, y, 0 if face > 0 else 180)
                r.put("SM_MM00404_Pc_Set_Up_Screen", dx + face * 0.43, y, -90 * face, desk)
                r.put("SM_MM43_PC_Chair", dx + face * 1.15, y + 0.15 * (-1) ** k, 180 + 25 * (k % 3 - 1) if face > 0 else 25 * (k % 3 - 1))
                r.put("SM_MM00410_Drawers", dx + face * 0.2, y + 0.75, 0 if face > 0 else 180)
    r.put("SM_MM00848_Boardroom_Table", -5.6, half - 4.4, 0)
    for k in (-1.6, 0, 1.6):
        r.put("SM_MM43_PC_Chair", -5.6 + k, half - 6.3, 90)
        r.put("SM_MM43_PC_Chair", -5.6 + k, half - 2.5, -90)
    r.put("SM_MM00397_White_Board_MM00397_White_Board_01", -5.6, half - 0.26, 0, 0.9)
    r.put("SM_MM00390_Printer", -13.2, -half + 1.4, 0)
    r.put("SM_MM00408_Water_Dispenser", -13.4, -3.0, 0)
    for y in (-half + 3.2, -half + 4.6, half - 3.2, half - 4.6):
        r.put("SM_MM00395_Shelving", -13.6, y, 90)
    for x, y in ((-12.9, 2.6), (-1.3, half - 1.2), (-1.3, -half + 1.1)):
        r.put("SM_MM00358_Interior_Planter_Square", x, y)
        r.put("SM_Shrub_02", x, y, 40 * x, 0.62)
    for y in (-10, -5, 0, 5, 10):
        for x in (-3.4, -8.4):
            r.lamp(x, y, high, 1.2, 0.3, 120000, 11)
    return r


def cabin():
    r = Room({})
    a, h = CABIN, 2.45
    r.box("carpet", -a - 0.05, a, -a, a, -0.1, 0.0)
    r.box("steel", -a - 0.05, a, -a, a, h, h + 0.1)
    r.box("steel", -a - 0.05, -a, -a, a, 0, h)
    for side in (-1, 1):
        r.box("wood", -a, a, side * a, side * (a + 0.05), 0, h)
        r.box("steel", -a + 0.1, a - 0.1, side * (a - 0.07), side * (a - 0.03), 0.95, 1.0)
        r.box("steel", a - 0.05, a, side * 0.8, side * a, 0, h)
    r.box("steel", a - 0.05, a, -0.8, 0.8, 2.4, h)
    r.lamp(0, 0, h, 1.2, 0.7, 18000, 4)
    r.box("panel", a - 0.2, a - 0.05, a - 0.03, a, 1.0, 1.5)
    return r


def shop(props, half, wide, high):
    r = Room(props)
    r.shell(half, high, "floorwood", "plaster", "ceiling")
    r.entrance(wide, high + 0.3)
    for side in (-1, 1):
        r.box("wood", -DEEP, -DEEP + 0.05, side * 0.4, side * (half - 0.2), 0, 2.6)
    # Clothes along both side walls, tables and racks in the middle, the till at the back.
    for side in (-1, 1):
        y = side * (half - 0.75)
        for x in (-2.6, -4.8, -7.0, -9.2):
            r.put("SM_MM74_Hangar_Rack_Standalone_1", x, y, 0)
            r.put("SM_MM00169-Hangin_Clothes_Row" if x in (-2.6, -7.0) else "SM_MM00169-Hangin_Clothes_Row_02", x, y, 90, 0.55)
        r.put("SM_MM00165_Standalone_Shelving_2m", -5.2, side * 5.8, 90)
        r.put("SM_MM00165_Standalone_Shelving_2m_v2", -8.4, side * 5.8, 90)
        r.put("SM_MM00165_Standalone_Shelving_2m_v3", -5.2, side * 3.0, 90)
        for x, pile in ((-1.6, "SM_MM00077-Mannequin_01"),):
            for y2 in (3.6, 5.4, 7.2):
                r.put(pile, x, side * y2, 90 * side + 90, 0.0)
        r.put("SM_MM00145_Long_Table", -9.4, side * 2.4, 0)
        table = r.top("SM_MM00145_Long_Table")
        for k, pile in enumerate(("SM_MM00169-Pants_Pile_01", "SM_MM00169_Clothing_Stack_01", "SM_MM00169-Pants_Pile_01", "SM_MM00169_Clothing_Stack_01")):
            r.put(pile, -10.1 + k * 0.45, side * 2.4, 90 * k, table)
    r.put("SM_MM98_Modular_Shop_Counters_Straight", -12.1, -1.1, 90)
    r.put("SM_MM98_Modular_Shop_Counters_Glass_Straight", -12.1, 1.1, 90)
    r.put("SM_MM00099_Cash_Register", -12.1, -0.9, 0, r.top("SM_MM98_Modular_Shop_Counters_Straight"))
    r.put("SM_MM00167_Urban_Hill_Clothing", -DEEP + 0.12, 0, 270, 2.75, 0.8)
    for y in (-8, -2.7, 2.7, 8):
        for x in (-3.5, -9.0):
            r.lamp(x, y, high - 0.3, 1.8, 0.12, 130000, 13)
    return r


def leaves(wide, high, glass):
    r = Room({})
    r.leaf(wide, high, glass)
    return r


def rooms(city, kerb, tower, shop_id):
    """The room descriptions, with where each front door is and which floors the lift serves."""
    props = json.loads((saved / "props.json").read_text())["props"]
    result = {}
    for b in city.buildings:
        if b["id"] not in (tower, shop_id):
            continue
        g = b["gap"]
        half = 3.5 * g["wide"]
        at = (g["p"][0] + g["d"][0] * g["wide"] / 2, g["p"][1] + g["d"][1] * g["wide"] / 2)
        entry = {"id": b["id"], "at": at, "yaw": g["yaw"], "z": kerb, "half": half, "wide": g["wide"], "out": g["out"]}
        if b["id"] == tower:
            storey = b["levels"][1]["z"] - b["levels"][0]["z"]
            entry.update(lobby=lobby(props, half, g["wide"], 5.4).data(), office=office(props, half, g["wide"], storey - 0.35).data(),
                         cabin=cabin().data(), floors=[kerb] + [round(v["z"], 3) for v in b["levels"]], lift=LIFT_X,
                         lift_leaf=leaves(0.8, 2.4, False).data())
            result["tower"] = entry
        else:
            entry["shop"] = shop(props, half, g["wide"], 5.0).data()
            result["shop"] = entry
        entry["leaf"] = leaves(DOOR / 2, DOOR_HIGH, True).data()
    return result
