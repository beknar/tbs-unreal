"""The two buildings of Seattle that were furnished by hand: Urban Outfitters and Century Square. make_city.py calls this inside Unreal."""
from collections import defaultdict

import unreal as u

import tbs_data as d


def inside(room, forward, side=0.0):
    """A place in a room, in centimetres: metres out of the front door and along the wall."""
    a = u.MathLibrary.degrees_to_radians(room["yaw"])
    c, s = u.MathLibrary.cos(a), u.MathLibrary.sin(a)
    return (room["at"][0] + c * forward - s * side) * 100, (room["at"][1] + s * forward + c * side) * 100


def furnish_all(city, boxes, fronts, place):
    def furnish(label, name, room, x, y, z, yaw, box, movable=False):
        actor = place(u.TBSBuilding, x, y, z, yaw, label, box)
        if movable:
            actor.set_movable()
        for mesh in d.room_meshes(name, room):
            actor.add_pieces(mesh, [u.Transform()])
        by_path = defaultdict(list)
        for path, px, py, pz, turn, scale in room["props"]:
            by_path[path].append(d.at(px, py, pz, turn, scale, scale, scale))
        for path, places in by_path.items():
            actor.add_pieces(u.load_asset(path), places)
        for lx, ly, lz, long, wide, lumens, reach in room["lights"]:
            actor.add_light(u.Vector(lx, ly, lz), u.Vector2D(long, wide), lumens, reach)
        return actor

    def door(label, leaf, x, y, z, yaw, box, width, title="", street_door=True, speed=3.0, high=270):
        actor = place(u.TBSDoor, x, y, z, yaw, label, box)
        for key, value in {"leaf": leaf, "leaf_width": width, "leaf_height": high, "title": title, "street": street_door, "speed": speed}.items():
            actor.set_editor_property(key, value)
        return actor

    shop, tower = city["rooms"]["shop"], city["rooms"]["tower"]
    shop_box, tower_box = boxes[shop["id"]], boxes[tower["id"]]
    leaf, lift_leaf = d.room_meshes("Leaf", shop["leaf"])[0], d.room_meshes("LiftLeaf", tower["lift_leaf"])[0]
    sx, sy = inside(shop, 0)
    furnish("Shop", "Shop", shop["shop"], sx, sy, shop["z"] * 100, shop["yaw"], shop_box)
    door("Shop door", leaf, sx, sy, shop["z"] * 100, shop["yaw"], shop_box, 120, "Urban Outfitters")
    tx, ty = inside(tower, 0)
    floors = [z * 100 for z in tower["floors"]]
    furnish("Lobby", "Lobby", tower["lobby"], tx, ty, floors[0], tower["yaw"], tower_box)
    door("Tower door", leaf, tx, ty, floors[0], tower["yaw"], tower_box, 120, "Century Square")
    office = furnish("Office", "Office", tower["office"], tx, ty, floors[1], tower["yaw"], tower_box, True)
    lx, ly = inside(tower, tower["lift"])
    cabin = furnish("Lift cabin", "Cabin", tower["cabin"], lx, ly, floors[0], tower["yaw"], tower_box, True)
    cx, cy = inside(tower, tower["lift"] + 1.34)
    wx, wy = inside(tower, -14.1)
    lift = place(u.TBSLift, lx, ly, floors[0], tower["yaw"], "Lift", tower_box)
    for key, value in {
            "cabin": cabin, "office": office, "fronts": fronts, "floors": floors, "title": "Century Square",
            "cabin_door": door("Cabin doors", lift_leaf, cx, cy, floors[0], tower["yaw"], tower_box, 80, "", False, 2.5, 240),
            "lobby_door": door("Lobby lift doors", lift_leaf, wx, wy, floors[0], tower["yaw"], tower_box, 80, "", False, 2.5, 240),
            "office_door": door("Office lift doors", lift_leaf, wx, wy, floors[1], tower["yaw"], tower_box, 80, "", False, 2.5, 240)}.items():
        lift.set_editor_property(key, value)
    if len(floors) != len(fronts) + 1:
        raise RuntimeError(f"{len(floors)} floors but {len(fronts)} fronts")

    class Hand:
        """Where to look at them from."""
        @staticmethod
        def places(person):
            person("4_shop", *inside(shop, -2.4, 1.5), shop["z"] * 100, shop["yaw"] + 180)
            person("5_lobby", *inside(tower, -2.4, 1.5), floors[0], tower["yaw"] + 180)
            person("6_office", *inside(tower, -9.0, 0.5), floors[23], tower["yaw"], "office", -6)
            person("8_tower", *inside(tower, 22, 8), 15, tower["yaw"] + 168, "stand", 14)

    return Hand
