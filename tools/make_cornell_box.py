#!/usr/bin/env python3
"""Generates tests/data/CornellBox.gltf, a mesh the tests import (the engine no longer shows it).

A classic Cornell box: white floor, ceiling and back wall, red left wall, green
right wall, two white blocks, and an emissive ceiling panel as the only light.
The box spans x and z in [-1, 1] and y in [0, 2]. Everything is written into a
single self-contained .gltf (geometry embedded as base64).

RayEngine.
"""
import base64, json, math, struct, pathlib

OUT = pathlib.Path(__file__).resolve().parent.parent / "tests" / "data" / "CornellBox.gltf"

materials = [
    {"name": "White", "pbrMetallicRoughness": {"baseColorFactor": [0.73, 0.73, 0.73, 1], "metallicFactor": 0.0, "roughnessFactor": 1.0}},
    {"name": "Red",   "pbrMetallicRoughness": {"baseColorFactor": [0.63, 0.065, 0.05, 1], "metallicFactor": 0.0, "roughnessFactor": 1.0}},
    {"name": "Green", "pbrMetallicRoughness": {"baseColorFactor": [0.14, 0.45, 0.091, 1], "metallicFactor": 0.0, "roughnessFactor": 1.0}},
    {"name": "Light", "pbrMetallicRoughness": {"baseColorFactor": [0.78, 0.78, 0.78, 1], "metallicFactor": 0.0, "roughnessFactor": 1.0},
     "emissiveFactor": [1.0, 0.85, 0.6], "extensions": {"KHR_materials_emissive_strength": {"emissiveStrength": 17.0}}},
]

def quad(p0, p1, p2, p3):
    """Quad with corners in counter-clockwise order seen from the side the normal faces."""
    n = normalize(cross(sub(p1, p0), sub(p3, p0)))
    return [p0, p1, p2, p3], [n] * 4, [0, 1, 2, 0, 2, 3]

def sub(a, b): return [a[i] - b[i] for i in range(3)]
def cross(a, b): return [a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0]]
def normalize(v):
    l = math.sqrt(sum(x * x for x in v)); return [x / l for x in v]

def block(cx, cz, sx, sy, sz, angle_deg):
    """Axis-aligned box rotated about y, standing on the floor."""
    a = math.radians(angle_deg); c, s = math.cos(a), math.sin(a)
    def p(x, y, z):
        return [cx + x * c - z * s, y, cz + x * s + z * c]
    hx, hz = sx / 2, sz / 2
    v = {k: p(*xyz) for k, xyz in {
        "lbf": (-hx, 0, hz), "rbf": (hx, 0, hz), "rbb": (hx, 0, -hz), "lbb": (-hx, 0, -hz),
        "ltf": (-hx, sy, hz), "rtf": (hx, sy, hz), "rtb": (hx, sy, -hz), "ltb": (-hx, sy, -hz)}.items()}
    faces = [
        ("ltf", "rtf", "rtb", "ltb")[::-1],  # top (normal +y)
        ("lbf", "rbf", "rtf", "ltf"),        # front (+z)
        ("rbb", "lbb", "ltb", "rtb"),        # back (-z)
        ("rbf", "rbb", "rtb", "rtf"),        # right (+x)
        ("lbb", "lbf", "ltf", "ltb"),        # left (-x)
    ]
    return [quad(*[v[k] for k in f]) for f in faces]

# Room surfaces, normals pointing into the room.
room = {
    "White": [
        quad([-1, 0, 1], [1, 0, 1], [1, 0, -1], [-1, 0, -1]),     # floor (+y)
        quad([-1, 2, -1], [1, 2, -1], [1, 2, 1], [-1, 2, 1]),     # ceiling (-y)
        quad([-1, 0, -1], [1, 0, -1], [1, 2, -1], [-1, 2, -1]),   # back wall (+z)
    ],
    "Red":   [quad([-1, 0, 1], [-1, 0, -1], [-1, 2, -1], [-1, 2, 1])],  # left wall (+x)
    "Green": [quad([1, 0, -1], [1, 0, 1], [1, 2, 1], [1, 2, -1])],      # right wall (-x)
    "Light": [quad([-0.25, 1.998, -0.25], [0.25, 1.998, -0.25], [0.25, 1.998, 0.25], [-0.25, 1.998, 0.25])],
}
room["White"] += block(0.33, 0.3, 0.6, 0.6, 0.6, -18) + block(-0.33, -0.3, 0.6, 1.2, 0.6, 17)

# Build one mesh with one primitive per material.
blob = bytearray()
accessors, views, primitives = [], [], []

def add_view(data, target):
    while len(blob) % 4: blob.append(0)
    views.append({"buffer": 0, "byteOffset": len(blob), "byteLength": len(data), "target": target})
    blob.extend(data)
    return len(views) - 1

for mat_index, mat in enumerate(materials):
    pos, nrm, idx = [], [], []
    for (p, n, i) in room[mat["name"]]:
        base = len(pos)
        pos += p; nrm += n; idx += [base + k for k in i]
    pv = add_view(b"".join(struct.pack("<3f", *v) for v in pos), 34962)
    nv = add_view(b"".join(struct.pack("<3f", *v) for v in nrm), 34962)
    iv = add_view(b"".join(struct.pack("<I", k) for k in idx), 34963)
    mins = [min(v[k] for v in pos) for k in range(3)]
    maxs = [max(v[k] for v in pos) for k in range(3)]
    accessors.append({"bufferView": pv, "componentType": 5126, "count": len(pos), "type": "VEC3", "min": mins, "max": maxs})
    accessors.append({"bufferView": nv, "componentType": 5126, "count": len(nrm), "type": "VEC3"})
    accessors.append({"bufferView": iv, "componentType": 5125, "count": len(idx), "type": "SCALAR"})
    a = len(accessors)
    primitives.append({"attributes": {"POSITION": a - 3, "NORMAL": a - 2}, "indices": a - 1, "material": mat_index})

gltf = {
    "asset": {"version": "2.0", "generator": "RayEngine tools/make_cornell_box.py"},
    "extensionsUsed": ["KHR_materials_emissive_strength"],
    "scene": 0,
    "scenes": [{"nodes": [0]}],
    "nodes": [{"name": "CornellBox", "mesh": 0}],
    "meshes": [{"name": "CornellBox", "primitives": primitives}],
    "materials": materials,
    "accessors": accessors,
    "bufferViews": views,
    "buffers": [{"byteLength": len(blob), "uri": "data:application/octet-stream;base64," + base64.b64encode(bytes(blob)).decode()}],
}
OUT.parent.mkdir(parents=True, exist_ok=True)
OUT.write_text(json.dumps(gltf, indent=1))
print(f"wrote {OUT} ({len(blob)} bytes of geometry)")
