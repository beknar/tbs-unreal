"""Lay out buildings from the City pack's pieces. Plain Python, so it can be tested without Unreal.

    python pipeline/building_kit.py        checks every building for gaps, using Saved/kit_bounds.json

How the pieces work: a panel starts at its pivot and runs 4 m towards -Y, with its outside facing +X.
A corner takes the last metre of one face and the first metre of the next. So a face of n panels is
4n + 2 metres long, and the next face is the same thing turned by -90 degrees.

A building's own origin is the ground at the left end of its front, seen from the street. It extends
towards -X (depth) and -Y (width). Units are centimetres.
"""
import json
import math
from pathlib import Path

PANEL, CORNER = 400, 100


def turn(x, y, yaw):
    a = math.radians(yaw)
    return x * math.cos(a) - y * math.sin(a), x * math.sin(a) + y * math.cos(a)


class Building:
    """Collects pieces as {mesh name: [(x, y, z, yaw)]} plus slabs as (centre, size, material)."""

    def __init__(self, name, nx, ny, sizes):
        self.name, self.nx, self.ny, self.sizes = name, nx, ny, sizes
        self.pieces, self.slabs, self.faces = {}, [], []
        self.top = 0
        self.blue_glass = False  # use our reflective glass in place of the pack's

    @property
    def width(self):
        return self.nx * PANEL + 2 * CORNER

    @property
    def depth(self):
        return self.ny * PANEL + 2 * CORNER

    def put(self, mesh, x, y, z, yaw=0):
        if mesh not in self.sizes:
            raise KeyError(f"{self.name}: no piece called {mesh}")
        self.pieces.setdefault(mesh, []).append((round(x, 2), round(y, 2), z, yaw % 360))

    def span(self, mesh):
        """How far a piece reaches along the wall, to the nearest half metre."""
        return round(-self.sizes[mesh]["min"][1] / 50) * 50

    def wrap(self, z, panels, corner=None, front=None, inset=0):
        """One ring of pieces. panels repeat along each face; front replaces some on the street side.

        front is {panel index: piece}; a piece wider than one panel uses up the panels it covers.
        inset is in whole panels: the ring shrinks by that many on every side.
        """
        nx, ny = self.nx - 2 * inset, self.ny - 2 * inset
        x, y = -inset * PANEL, -inset * PANEL
        for side in range(4):
            yaw = -90 * side
            dx, dy = turn(0, -1, yaw)
            length = (nx if side % 2 == 0 else ny) * PANEL
            at, end = CORNER, CORNER + length
            covered = []
            while at < end:
                index = (at - CORNER) // PANEL
                on_grid = (at - CORNER) % PANEL == 0
                mesh = panels[int(index) % len(panels)]
                if side == 0 and front and on_grid and index in front:
                    mesh = front[index]
                if at + self.span(mesh) > end:
                    mesh = next(p for p in panels if at + self.span(p) <= end)
                self.put(mesh, x + dx * at, y + dy * at, z, yaw)
                covered.append((at, at + self.span(mesh)))
                at += self.span(mesh)
            vx, vy = x + dx * (end + CORNER), y + dy * (end + CORNER)
            if corner:
                # Some corners have their pivot on the vertex, the rest a metre before it.
                back = 0 if self.sizes[corner]["max"][1] > 50 else CORNER
                self.put(corner, vx - dx * back, vy - dy * back, z, yaw)
            self.faces.append((z, side, covered, end, corner))
            x, y = vx, vy

    def slab(self, z, inset=0, thick=30, material="roof", grow=0):
        """A flat floor or roof whose top is at z."""
        m = inset * PANEL - grow
        self.slabs.append(((-self.depth / 2, -self.width / 2, z - thick / 2),
                           (self.depth - 2 * m, self.width - 2 * m, thick), material))
        self.top = max(self.top, z)

    def roof(self, mesh, across, back, yaw=0, z=None, inset=0):
        """Something standing on the roof, placed by fractions of the width and depth."""
        m = inset * PANEL
        self.put(mesh, -m - back * (self.depth - 2 * m), -m - across * (self.width - 2 * m),
                 self.top if z is None else z, yaw)


def glass_tower(s):
    b = Building("Glass tower", 7, 5, s)
    b.blue_glass = True
    k = "SM_MM00256_"
    b.wrap(0, [k + "Ground_Window_01"], k + "Ground_Corner_Right", {3: k + "Ground_Door_03"})
    z = 600
    for floor in range(24):
        b.wrap(z, [k + ("First_Window_02" if floor % 8 == 7 else "First_Window_01")], k + "First_Corner_Right_01")
        z += 400
    b.slab(z)
    b.wrap(z, [k + "Rooftop_Trim"], k + "Rooftop_Trim_Corner_Right")
    # The upper part steps in by one panel all round.
    for floor in range(8):
        b.wrap(z, [k + "First_Window_01"], k + "First_Corner_Right_01", inset=1)
        z += 400
    b.slab(z, inset=1)
    b.wrap(z, [k + "Rooftop_Trim"], k + "Rooftop_Trim_Corner_Right", inset=1)
    b.roof("SM_MM00575_Rooftop_Antenna_Structure", 0.5, 0.5, inset=1)
    b.roof("SM_MM00571_Rooftop_Air_Ventilation_System", 0.2, 0.5, inset=1)
    b.roof("SM_MM00571_Rooftop_Air_Ventilation_System", 0.8, 0.5, inset=1)
    return b


def headquarters(s):
    b = Building("Glass headquarters", 8, 6, s)
    b.blue_glass = True
    k = "SM_MM00252-"
    b.wrap(0, [k + "GroundFloor_H_Windows_01"], k + "GroundFloor_H_Corner", {3: k + "GroundFloor_H_Door_03_Large"})
    z = 700
    for _ in range(22):
        b.wrap(z, [k + "GroundFloor_2M_Windows"], k + "GroundFloor_2M_Corner")
        z += 200
    b.wrap(z, [k + "Top_Floor_01", k + "Top_Floor_02"], k + "Top_Floor_Corner_01")
    z += 400
    b.slab(z)
    b.wrap(z, [k + "Roof_Trim_01"], k + "Roof_Trim_01_Corner")
    b.roof("SM_MM00570_Rooftop_Air_Ventilation_System", 0.3, 0.5)
    b.roof("SM_MM00571_Rooftop_Air_Ventilation_System", 0.6, 0.5)
    b.roof("SM_MM00577_Rooftop_Door_Double", 0.8, 0.6)
    return b


def office_block(s):
    b = Building("Office block", 10, 5, s)
    k = "SM_MM00255_"
    b.wrap(0, [k + "Ground_H_Window_01"], "SM_MM00255-Ground_H_Corner_Right",
           {4: k + "Ground_H_Door_01", 5: k + "Ground_H_Door_01"})
    z = 600
    for _ in range(11):
        b.wrap(z, [k + "First_Window_01", k + "First_Window_01", k + "First_Window_03"], k + "First_Corner_Right_01")
        z += 400
    b.slab(z)
    b.wrap(z, [k + "Rooftop_Trim"], k + "Rooftop_Trim_Corner_Right")
    for across in (0.2, 0.4, 0.6):
        b.roof("SM_MM00571_Rooftop_Air_Ventilation_System", across, 0.5)
    b.roof("SM_MM00577_Rooftop_Door_Single", 0.8, 0.6)
    return b


def creative_office(s):
    b = Building("Creative office", 6, 4, s)
    k = "SM_MM00255-"
    b.wrap(0, [k + "Ground_Window_03"], "SM_MM00255_Ground_Corner_Right", {2: k + "Ground_Door_03", 3: k + "Ground_Door_03"})
    z = 300
    rows = ([5, 4, 7], [6, 5, 8], [4, 6, 5], [7, 5, 6], [5, 8, 6])
    for row in rows:
        b.wrap(z, [f"{k}First_Window_0{n}" for n in row], k + "First_Corner_Right_04")
        z += 400
    b.slab(z)
    b.wrap(z, ["SM_MM00255_Rooftop_Trim"], "SM_MM00255_Rooftop_Trim_Corner_Right")
    b.roof("SM_MM00520_Rooftop_Air_Ventilation_System", 0.3, 0.5)
    b.roof("SM_MM00577_Rooftop_Door_Single", 0.75, 0.6)
    return b


def apartments(s):
    b = Building("Apartments", 8, 4, s)
    k = "SM_MM00253_"
    b.wrap(0, [k + "Ground_Window_01"], k + "Ground_Corner_Right", {3: k + "Ground_Door_01", 4: k + "Ground_Door_01"})
    z = 600
    for floor in range(9):
        row = [k + "First_Window_003_Vista", k + "First_Window_01"]
        b.wrap(z, row if floor % 2 else row[::-1], k + "First_Corner_Right")
        z += 400
    b.slab(z)
    b.wrap(z, ["SM_MM00251-Building_04_Roof_Trim"], "SM_MM00251-Building_04_Roof_Trim_Corner_Right")
    b.roof("SM_MM00577_Rooftop_Door_Single", 0.5, 0.6)
    b.roof("SM_MM00574_Rooftop_Antennas_Straight", 0.25, 0.4)
    return b


def hotel(s):
    b = Building("Hotel", 6, 4, s)
    k = "SM_MM00249_Building_02_"
    b.wrap(0, [k + "Ground_Wall_2"], k + "Wall_Corner_Right", {2: k + "Ground_Door", 3: k + "Ground_Door"})
    z = 400
    for _ in range(8):
        b.wrap(z, [k + "Window", k + "Window_2"], k + "Wall_Corner_Right_Short")
        z += 400
    b.slab(z)
    b.wrap(z, [k + "Roof_Trim_Tall"], k + "Roof_Trim_Tall_Right_Corner")
    b.roof("SM_MM00571_Rooftop_Air_Ventilation_System", 0.3, 0.5)
    b.roof("SM_MM00577_Rooftop_Door_Single", 0.7, 0.6)
    return b


def stone_midrise(s):
    b = Building("Stone mid-rise", 6, 5, s)
    k = "SM_MM00251-Building_04_"
    b.wrap(0, ["SM_MM00250_Ground_Window_01"], "SM_MM00250_Ground_Corner_Right",
           {2: "SM_MM00250_Ground_Door_01", 3: "SM_MM00250_Ground_Door_01"})
    z = 600
    for _ in range(6):
        b.wrap(z, [k + "First_Window", k + "First_Window_2"], k + "Corner_Right")
        z += 400
    b.slab(z)
    b.wrap(z, [k + "Roof_Trim"], k + "Roof_Trim_Corner_Right")
    b.roof("SM_MM00570_Rooftop_Air_Ventilation_System", 0.35, 0.5)
    b.roof("SM_MM00577_Rooftop_Door_Single", 0.75, 0.6)
    return b


def brick_walkup(s):
    b = Building("Brick walk-up", 4, 3, s)
    k = "SM_MM00257_"
    b.wrap(0, [k + "Ground_Window"], k + "Ground_Corner_Right", {1: k + "Ground_Door_01"})
    b.wrap(500, [k + "Middle_Trim"], k + "Middle_Trim_Corner_Right")
    z = 600
    for _ in range(4):
        b.wrap(z, [k + "First_Window_01", k + "First_Window_03"], k + "First_Corner_Right")
        z += 300
    b.slab(z)
    b.wrap(z, [k + "Rooftop_Trim"], k + "Rooftop_Trim_Corner_Right")
    b.roof("SM_MM00576_Rooftop_Water_Tank", 0.35, 0.55)
    b.roof("SM_MM00578_Rooftop_Ventilation_Chimney_Brick_01", 0.75, 0.3)
    b.roof("SM_MM00578_Rooftop_Ventilation_Chimney_Brick_03", 0.75, 0.7)
    return b


def civic_hall(s):
    b = Building("Civic building", 7, 6, s)
    k = "SM_MM00254_"
    # Glass set back one panel behind a colonnade.
    g = "SM_MM00256_"
    b.wrap(0, [g + "Ground_Window_01"], g + "Ground_Corner_Right", {2: g + "Ground_Door_04"}, inset=1)
    seen = set()
    for i in range(0, b.nx + 1):
        for x in (-80, 80 - b.depth):
            seen.add((x, -CORNER - i * PANEL))
    for i in range(0, b.ny + 1):
        for y in (-80, 80 - b.width):
            seen.add((-CORNER - i * PANEL, y))
    # The four outer corners have a column from each direction; keep one of them.
    corners = {(-80, -CORNER), (-80, -CORNER - b.nx * PANEL), (80 - b.depth, -CORNER), (80 - b.depth, -CORNER - b.nx * PANEL)}
    for x, y in sorted(seen):
        near = any((x, y) != c and abs(x - c[0]) < 60 and abs(y - c[1]) < 60 for c in corners)
        if not near:
            b.put(k + "Ground_Pillar", x, y, 0)
    z = 600
    b.slab(z + 1, thick=30, material="concrete")
    for _ in range(4):
        b.wrap(z, [k + "First_Window"], k + "First_Corner_Right")
        z += 400
    b.slab(z)
    b.wrap(z, [k + "Rooftop_Trim"], k + "Rooftop_Trim_Corner_Right")
    b.roof("SM_MM00571_Rooftop_Air_Ventilation_System", 0.3, 0.5)
    b.roof("SM_MM00571_Rooftop_Air_Ventilation_System", 0.7, 0.5)
    return b


def parking_garage(s):
    """Open decks: 8 m floor plates on columns, with a ramp up the back bay."""
    b = Building("Parking garage", 0, 0, s)
    bays_x, bays_y, levels = 4, 3, 5
    width, depth = bays_x * 800, bays_y * 800
    k = "SM_MM00259-"
    for level in range(levels):
        z = level * 400
        for i in range(bays_x):
            for j in range(bays_y):
                # The two plates above the ramp stay open.
                if level and j == bays_y - 1 and i in (0, 1):
                    continue
                b.put(k + "Floor_Panel_02_final", -(j + 1) * 800, -i * 800, z - 25)
        if level < levels - 1:
            for i in range(bays_x + 1):
                for j in range(bays_y + 1):
                    x = min(max(-j * 800, 45 - depth), -45)
                    y = min(max(-i * 800, 45 - width), -45)
                    b.put(k + "Pillar_01_final", x, y, z)
            # Up along the back bay, rising towards -Y.
            b.put(k + "Ramp_final", 800 - depth, 0, z - 25, -90)
        # Railings run along +X from their pivot, on every edge but the street side of level 0.
        for i in range(width // 400):
            if level:
                b.put(k + "Railing_02_final", 0, -i * 400, z, -90)
            b.put(k + "Railing_02_final", -depth, i * 400 - width, z, 90)
        for i in range(depth // 400):
            b.put(k + "Railing_02_final", i * 400 - depth, 0, z, 0)
            b.put(k + "Railing_02_final", -i * 400, -width, z, 180)
    b.top = (levels - 1) * 400
    b.size = (width, depth)
    return b


NORTH = [glass_tower, stone_midrise, headquarters, brick_walkup, apartments]
SOUTH = [office_block, hotel, civic_hall, parking_garage, creative_office]


def footprint(b):
    return getattr(b, "size", (b.width, b.depth))


def check(b):
    """Every face must be covered end to end, and no piece may be stretched past its corner."""
    problems = []
    for z, side, covered, end, corner in b.faces:
        at = CORNER
        for start, stop in covered:
            if start != at:
                problems.append(f"gap at {at} on side {side}, height {z}")
            at = stop
        if at != end:
            problems.append(f"side {side} at height {z} ends at {at}, not {end}")
        if corner is None:
            problems.append(f"no corner on side {side} at height {z}")
    return problems


if __name__ == "__main__":
    sizes = json.loads((Path(__file__).resolve().parent.parent / "Saved/kit_bounds.json").read_text())
    bad = 0
    for make in NORTH + SOUTH:
        b = make(sizes)
        found = check(b)
        bad += len(found)
        w, d = footprint(b)
        count = sum(map(len, b.pieces.values()))
        tris = sum(len(p) * sizes[m]["tris"] for m, p in b.pieces.items())
        plain = sum(len(p) * sizes[m]["tris"] for m, p in b.pieces.items() if not sizes[m]["nanite"])
        print(f"{b.name:20} {w / 100:.0f} x {d / 100:.0f} m, {b.top / 100:.0f} m tall, {count} pieces of "
              f"{len(b.pieces)} kinds, {tris:,} triangles ({plain:,} without Nanite)", *found[:4], sep="\n    " if found else "")
    raise SystemExit(bool(bad))
