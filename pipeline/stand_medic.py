"""Make the browser game's Medic ready for Unreal: 1.70 m tall with her feet on the ground, without her clips.

    .venv\\Scripts\\python pipeline\\stand_medic.py [medic.glb of the browser game]

Her file holds a figure one metre tall. Scaling her while importing puts the scale in the skeleton's root as well, so the
size goes into the points and the bones here. Writes Saved/medic.glb, which make_classes.py imports.
"""
import json
import struct
import sys
from pathlib import Path

import numpy as np

repo = Path(__file__).resolve().parent.parent
source = Path(sys.argv[1]) if len(sys.argv) > 1 else repo.parent / "tbs-threejs/public/models/medic.glb"
HEIGHT = 1.70
blob = source.read_bytes()
length = struct.unpack_from("<I", blob, 12)[0]
gltf, data = json.loads(blob[20:20 + length]), blob[28 + length:]
KINDS = {5121: "u1", 5123: "<u2", 5125: "<u4", 5126: "<f4"}
WIDTH = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}


def read(index):
    a = gltf["accessors"][index]
    view = gltf["bufferViews"][a["bufferView"]]
    if "byteStride" in view or "sparse" in a:
        raise SystemExit("the file is laid out in a way this script does not read")
    start = view.get("byteOffset", 0) + a.get("byteOffset", 0)
    return np.frombuffer(data, KINDS[a["componentType"]], a["count"] * WIDTH[a["type"]], start).reshape(a["count"], -1)


def local(node):
    if "matrix" in node:
        return np.array(node["matrix"], float).reshape(4, 4).T
    x, y, z, w = node.get("rotation", (0, 0, 0, 1))
    turn = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)], [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                     [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])
    m = np.eye(4)
    m[:3, :3] = turn * np.array(node.get("scale", (1, 1, 1)))
    m[:3, 3] = node.get("translation", (0, 0, 0))
    return m


parent = {c: i for i, n in enumerate(gltf["nodes"]) for c in n.get("children", ())}


def world(i):
    m = local(gltf["nodes"][i])
    while i in parent:
        i = parent[i]
        m = local(gltf["nodes"][i]) @ m
    return m


skin, part = gltf["skins"][0], gltf["meshes"][0]["primitives"][0]
joints = skin["joints"]
rest = np.array([world(j) for j in joints])
bind = read(skin["inverseBindMatrices"]).reshape(-1, 4, 4).transpose(0, 2, 1).astype(float)
place = rest @ bind
points, normals = (read(part["attributes"][k]).astype(float) for k in ("POSITION", "NORMAL"))
weights = read(part["attributes"]["WEIGHTS_0"]).astype(float)
weights /= weights.sum(1, keepdims=True)
blend = np.einsum("vj,vjab->vab", weights, place[read(part["attributes"]["JOINTS_0"]).astype(int)])
points = np.einsum("vab,vb->va", blend, np.c_[points, np.ones(len(points))])[:, :3]
normals = np.einsum("vab,vb->va", blend[:, :3, :3], normals)
normals /= np.maximum(np.linalg.norm(normals, axis=1, keepdims=True), 1e-9)
low, high = points.min(0), points.max(0)
scale = HEIGHT / (high[1] - low[1])
shift = np.array([(low[0] + high[0]) / 2, low[1], (low[2] + high[2]) / 2])
print("before", low.round(3), high.round(3), "scale", round(scale, 4))
points = (points - shift) * scale
rest[:, :3, 3] = (rest[:, :3, 3] - shift) * scale
for m in rest:                                      # drop rounding: bones only turn
    a, _, b = np.linalg.svd(m[:3, :3])
    m[:3, :3] = a @ b
# The root belongs on the ground between her feet.
top = [k for k, j in enumerate(joints) if parent.get(j) not in joints]
if [gltf["nodes"][joints[k]]["name"] for k in top] != ["root"]:
    raise SystemExit("the skeleton does not start at root")
rest[top[0]] = np.eye(4)

out, views, accessors = bytearray(), [], []


def add(raw, target=None):
    out.extend(b"\0" * (-len(out) % 4))
    views.append({"buffer": 0, "byteOffset": len(out), "byteLength": len(raw), **({"target": target} if target else {})})
    out.extend(raw)
    return len(views) - 1


def keep(values, kind, component, target=None, box=False):
    values = np.ascontiguousarray(values, KINDS[component])
    extra = {"min": values.min(0).tolist(), "max": values.max(0).tolist()} if box else {}
    accessors.append({"bufferView": add(values.tobytes(), target), "componentType": component, "count": len(values), "type": kind, **extra})
    return len(accessors) - 1


def same(index, target):
    a = gltf["accessors"][index]
    return keep(read(index), a["type"], a["componentType"], target)


attributes = {"POSITION": keep(points, "VEC3", 5126, 34962, True), "NORMAL": keep(normals, "VEC3", 5126, 34962),
              **{k: same(part["attributes"][k], 34962) for k in ("TEXCOORD_0", "JOINTS_0", "WEIGHTS_0")}}
nodes = []
for k, j in enumerate(joints):
    above = joints.index(parent[j]) if parent.get(j) in joints else None
    m = np.linalg.inv(rest[above]) @ rest[k] if above is not None else rest[k]
    children = [joints.index(c) for c in gltf["nodes"][j].get("children", ()) if c in joints]
    nodes.append({"name": gltf["nodes"][j]["name"], "matrix": m.T.reshape(-1).tolist(), **({"children": children} if children else {})})
nodes.append({"name": "Medic", "mesh": 0, "skin": 0})
inverse = keep(np.linalg.inv(rest).transpose(0, 2, 1).reshape(-1, 16), "MAT4", 5126)
image = gltf["images"][0]
view = gltf["bufferViews"][image["bufferView"]]
picture = add(data[view.get("byteOffset", 0):view.get("byteOffset", 0) + view["byteLength"]])
made = {"asset": {"version": "2.0"}, "scene": 0, "scenes": [{"nodes": [top[0], len(nodes) - 1]}], "nodes": nodes,
        "meshes": [{"name": "Medic", "primitives": [{"attributes": attributes, "indices": same(part["indices"], 34963), "material": 0}]}],
        "skins": [{"joints": list(range(len(joints))), "skeleton": top[0], "inverseBindMatrices": inverse}],
        "materials": [{"name": "M_Medic", "pbrMetallicRoughness": {"baseColorTexture": {"index": 0}, "metallicFactor": 0, "roughnessFactor": 0.75}}],
        "textures": [{"source": 0}], "images": [{"name": "T_Medic", "mimeType": image["mimeType"], "bufferView": picture}],
        "bufferViews": views, "accessors": accessors}
out.extend(b"\0" * (-len(out) % 4))
made["buffers"] = [{"byteLength": len(out)}]
text = json.dumps(made).encode()
text += b" " * (-len(text) % 4)
target = repo / "Saved/medic.glb"
target.write_bytes(struct.pack("<4sIIII", b"glTF", 2, 28 + len(text) + len(out), len(text), 0x4E4F534A) + text + struct.pack("<II", len(out), 0x004E4942) + out)
heads = {gltf["nodes"][j]["name"]: rest[k][:3, 3].round(3).tolist() for k, j in enumerate(joints) if gltf["nodes"][j]["name"] in ("root", "pelvis", "head", "ball_l", "hand_r")}
print("after", points.min(0).round(3), points.max(0).round(3), heads)
