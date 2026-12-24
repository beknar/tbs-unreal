"""Look through the browser game's cached OpenStreetMap extracts for what its import left out: rivers whose outline
leaves the extract, and which 'buildings' lie under ground. Writes data/<city>/extra.json.

    .venv\\Scripts\\python pipeline/find_rivers.py [city ...]          needs osmium, pyproj and tbs-threejs beside this folder
"""
import json
import math
import sys
from pathlib import Path
from xml.etree import ElementTree as ET

import shapely
from pyproj import Transformer
from shapely import LineString, Point, Polygon
from shapely.ops import polygonize, unary_union

repo = Path(__file__).resolve().parent.parent
browser = repo.parent / "tbs-threejs"
REACH = 2000


def read(city):
    nodes, ways, rels = {}, {}, {}
    if city == "moscow":
        for path in sorted((browser / ".export").glob("moscow[0-9]*.osm")):
            for el in ET.parse(path).getroot():
                if el.tag not in ("node", "way", "relation"):
                    continue
                key, tags = int(el.get("id")), {t.get("k"): t.get("v") for t in el.findall("tag")}
                if el.tag == "node":
                    nodes[key] = (float(el.get("lon")), float(el.get("lat")))
                elif el.tag == "way":
                    ways[key] = ([int(n.get("ref")) for n in el.findall("nd")], tags)
                else:
                    rels[key] = ([(int(m.get("ref")), m.get("role")) for m in el.findall("member") if m.get("type") == "way"], tags)
        return nodes, ways, rels
    import osmium
    path = next((browser / ".export").glob(f"{city}-*.osm.pbf"))
    for item in osmium.FileProcessor(str(path)):
        if item.is_node():
            nodes[item.id] = (item.location.lon, item.location.lat)
        elif item.is_way():
            ways[item.id] = ([n.ref for n in item.nodes], dict(item.tags))
        else:
            rels[item.id] = ([(m.ref, m.role) for m in item.members if m.type == "w"], dict(item.tags))
    return nodes, ways, rels


def main():
    for city in sys.argv[1:] or ("warsaw", "moscow", "berlin", "paris", "midtown"):
        data = json.loads((browser / f"cities/{city}/map.json").read_text(encoding="utf8"))
        nodes, ways, rels = read(city)
        lon, lat = data["center"]
        proj = Transformer.from_crs("EPSG:4326", f"+proj=aeqd +lat_0={lat} +lon_0={lon} +datum=WGS84 +units=m", always_xy=True)
        xy = {}

        def line(way):
            pts = []
            for n in ways[way][0]:
                if n in nodes:
                    if n not in xy:
                        x, y = proj.transform(*nodes[n])
                        xy[n] = (round(x, 2), round(-y, 2))
                    pts.append(xy[n])
            return LineString(pts) if len(pts) > 1 else None

        box = shapely.box(-REACH, -REACH, REACH, REACH)
        known = unary_union([Polygon(r[0], r[1:]).buffer(0) for r in data["water"]])
        banks, isles = [], []
        for members, tags in rels.values():
            if tags.get("natural") == "water" or tags.get("waterway") == "riverbank":
                for way, role in members:
                    if way in ways and (g := line(way)) is not None and g.intersects(box):
                        (isles if role == "inner" else banks).append(g)
        # The middle of a river marks which side of its banks is wet.
        middles = [g for w, (_, tags) in ways.items() if tags.get("waterway") in ("river", "canal") and tags.get("tunnel") != "yes" and (g := line(w)) is not None and g.intersects(box)]
        pieces = list(polygonize(unary_union([box.exterior, *banks, *isles]))) if banks else []
        wet = []
        for piece in pieces:
            inner = piece.buffer(-2)
            share = sum(m.intersection(inner).length for m in middles)
            if share > 40 and piece.area < 0.35 * box.area:
                wet.append(piece)
        # The other three cities came with theirs.
        found = unary_union(wet).difference(known.buffer(0.5)) if wet and city in ("moscow", "paris") else Polygon()
        found = found.buffer(-1).buffer(1)
        found = unary_union([p for p in shapely.get_parts(found) if p.area > 400]) if not found.is_empty else found
        # Buildings under the ground, or that only stand on stilts over a street.
        under = []
        for s in data["sites"]:
            key = s["id"]
            tags = (ways.get(int(key[1:]), (0, {})) if key[0] == "w" else rels.get(int(key[1:]), (0, {})))[1]
            below = tags.get("layer", "0").startswith("-")
            if tags.get("location") == "underground" or (below and tags.get("building") == "garage") or tags.get("layer", "0").startswith(("-2", "-3", "-4")):
                under.append((key, s["name"], round(Polygon(s["rings"][0]).area), {k: v for k, v in tags.items() if k in ("location", "layer", "level", "building", "railway", "shop")}))
        print(city, len(banks), "banks", len(middles), "middles", len(pieces), "pieces; new water", round(found.area), "m2", [tuple(map(round, p.bounds)) for p in shapely.get_parts(found) if not p.is_empty][:8])
        print("   underground:", len(under), sorted(under, key=lambda u: -u[2])[:8])
        rings = [[[list(map(lambda v: round(v, 2), c)) for c in r.coords[:-1]] for r in (p.exterior, *p.interiors)] for p in shapely.get_parts(found.simplify(0.15)) if p.geom_type == "Polygon" and not p.is_empty]
        folder = repo / "data" / city
        folder.mkdir(parents=True, exist_ok=True)
        (folder / "extra.json").write_text(json.dumps({"water": rings, "underground": sorted(u[0] for u in under)}, separators=(",", ":")))


main()
