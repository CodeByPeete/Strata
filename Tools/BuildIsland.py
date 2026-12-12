"""Generate the original low-poly meshes for the Observatory sample, using only Python 3."""
import json
import random
import struct
import zlib
from collections import defaultdict
from math import cos, sin, sqrt, tau
from pathlib import Path

OUTPUT = Path(__file__).resolve().parents[1] / "Sandbox" / "Models"
rng = random.Random(24)
faces = defaultdict(list)

# Colors are authored in sRGB. Export linear material factors, with a lightly
# stippled base texture on painted surfaces.
palette = {
    "glass": "a5eaff", "pane": "ffffff",
    "ivory": "fff1ce", "coral": "ee4633", "red": "aa2c26", "timber": "814532",
    "oak": "cd8453", "slate": "24405b", "night": "14283f", "brass": "efa341",
    "window": "268dba", "chalk": "f8edd2", "granite": "667794", "stone": "8798ab",
    "basalt": "435670", "deep": "384460", "moss": "599d58", "meadow": "91c950",
    "fern": "67ae44", "leaf": "168763", "pine": "086259", "mint": "3eaa64",
    "sand": "e6bf81", "gold": "ffb323", "foam": "f0ffff", "water": "1baed0",
    "aqua": "46e1e4", "cloud": "ebf6ff", "shadow": "94aabb", "pearl": "ffdeb0",
}


def png(alpha=None):
    def block(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data))

    rows = bytearray()
    for y in range(32):
        rows.append(0)
        for x in range(32):
            rows.extend([rng.randrange(232, 256) - (y % 8 == 0) * 9] * 3)
            if alpha is not None:
                rows.append(alpha)
    color_type = 2 if alpha is None else 6
    return (b"\x89PNG\r\n\x1a\n" + block(b"IHDR", struct.pack(">IIBBBBB", 32, 32, 8, color_type, 0, 0, 0))
            + block(b"IDAT", zlib.compress(bytes(rows))) + block(b"IEND", b""))


def animate_pennant(document, pack):
    # A strip on a chain of five joints. Intermediate columns blend between their neighbors.
    positions, joints, weights = [], [], []
    for segment in range(16):
        for index, edge in ((0, -1), (1, -1), (1, 1), (0, -1), (1, 1), (0, 1)):
            t = (segment + index) / 16
            positions.append((0.88 * t, 5.61 + (0.17 - 0.145 * t) * edge, 0))
            joint = min(int(t * 4), 3)
            blend = t * 4 - joint
            joints.append((joint, joint + 1, 0, 0))
            weights.append((1 - blend, blend, 0, 0))

    attributes = dict(POSITION=pack(positions, "VEC3"), JOINTS_0=pack(joints, "VEC4", True),
                      WEIGHTS_0=pack(weights, "VEC4"))
    fabric = dict(name="Signal red", doubleSided=True, emissiveFactor=[0.35, 0.015, 0.01],
                  pbrMetallicRoughness=dict(baseColorFactor=[1, 0.04, 0.02, 1], metallicFactor=0, roughnessFactor=0.8))
    document["materials"].append(fabric)
    document["meshes"].append(dict(primitives=[dict(attributes=attributes, material=len(document["materials"]) - 1)]))
    document["nodes"].append(dict(name="Pennant", mesh=1, skin=0))
    document["scenes"][0]["nodes"].extend([1, 2])

    bind = []
    for i in range(5):
        node = dict(name=f"Fold {i}", translation=[0.22, 0, 0] if i else [0, 5.61, 0])
        if i < 4:
            node["children"] = [3 + i]
        document["nodes"].append(node)
        bind.append((1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -i * 0.22, -5.61, 0, 1))
    document["skins"] = [dict(joints=list(range(2, 7)), inverseBindMatrices=pack(bind, "MAT4"))]

    clips = []
    for name, duration, flex in (("Breeze", 1.65, 0.14), ("Gale", 0.9, 0.25)):
        times = pack([(duration * i / 16,) for i in range(17)], "SCALAR")
        samplers, channels = [], []
        for i in range(5):
            keys = []
            for frame in range(17):
                angle = flex * sin(tau * frame / 16 - i * 1.25)
                keys.append((0, 0.8 * sin(angle), 0.6 * sin(angle), cos(angle)))
            samplers.append(dict(input=times, output=pack(keys, "VEC4")))
            channels.append(dict(sampler=i, target=dict(node=i + 2, path="rotation")))
        clips.append(dict(name=name, channels=channels, samplers=samplers))
    document["animations"] = clips


def write(name):
    data = bytearray()
    views, accessors, primitives, materials = [], [], [], []

    def store(chunk):
        views.append(dict(buffer=0, byteOffset=len(data), byteLength=len(chunk)))
        data.extend(chunk)
        data.extend(bytes(-len(data) % 4))
        return len(views) - 1

    def pack(values, kind, byte=False):
        fmt = "<" + ("B" if byte else "f") * len(values[0])
        index = store(b"".join(struct.pack(fmt, *v) for v in values))
        entry = dict(bufferView=index, componentType=5121 if byte else 5126, count=len(values), type=kind)
        if kind in ("VEC3", "VEC2", "SCALAR"):
            entry.update(min=list(map(min, zip(*values))), max=list(map(max, zip(*values))))
        accessors.append(entry)
        return len(accessors) - 1

    for key, vertices in faces.items():
        color = [(c / 255.0) ** 2.2 for c in bytes.fromhex(palette[key])]
        metal = key in ("brass", "slate", "night")
        pbr = dict(baseColorFactor=color + [1], metallicFactor=0.56 if metal else 0,
                   roughnessFactor=0.32 if metal or key in ("water", "window") else 0.81,
                   baseColorTexture=dict(index=0))
        mat = dict(name=key, pbrMetallicRoughness=pbr)
        if key in ("window", "water", "cloud", "foam", "aqua", "pearl"):
            mat["emissiveFactor"] = [c * 0.28 for c in color]
        if key in ("glass", "pane"):
            mat["alphaMode"] = "BLEND"
            pbr["baseColorFactor"][3] = 0.16 if key == "glass" else 0.75
            pbr["roughnessFactor"] = 0.18
        materials.append(mat)
        texcoords = [(0, 0), (0, 1), (1, 0)] * (len(vertices) // 3)
        primitives.append(dict(attributes=dict(POSITION=pack(vertices, "VEC3"), TEXCOORD_0=pack(texcoords, "VEC2")),
                               material=len(materials) - 1))

    # The pane multiplies 2/3 texture alpha by 3/4 material alpha for half opacity.
    image = store(png(170 if name == "Glass" else None))
    document = dict(asset=dict(version="2.0", generator="Strata"), scene=0, scenes=[dict(nodes=[0])],
                    nodes=[dict(name=name, mesh=0)], meshes=[dict(primitives=primitives)], materials=materials,
                    accessors=accessors, bufferViews=views, buffers=[dict(byteLength=len(data))],
                    images=[dict(bufferView=image, mimeType="image/png")], textures=[dict(source=0)])

    if name == "Lighthouse":
        animate_pennant(document, pack)
    if name == "Clouds":
        times = pack([(i / 4,) for i in range(33)], "SCALAR")
        offsets = pack([(0.21 * sin(i * tau / 32), 0.12 * sin(i * tau / 16), 0) for i in range(33)], "VEC3")
        sampler = dict(input=times, output=offsets)
        channel = dict(sampler=0, target=dict(node=0, path="translation"))
        document["animations"] = [dict(name="Drift", channels=[channel], samplers=[sampler])]

    document["buffers"][0]["byteLength"] = len(data)
    text = json.dumps(document, separators=(",", ":")).encode()
    text += b" " * (-len(text) % 4)
    header = struct.pack("<4sIIII", b"glTF", 2, 28 + len(text) + len(data), len(text), 0x4e4f534a)
    (OUTPUT / (name + ".glb")).write_bytes(header + text + struct.pack("<II", len(data), 0x004e4942) + data)
    faces.clear()


def tri(color, a, b, c):
    faces[color].extend([a, b, c])


def quad(color, a, b, c, d):
    tri(color, a, b, c)
    tri(color, a, c, d)


def ring(x, y, z, radius, sides=16, phase=0, aspect=1):
    return [(x + radius * cos(a), y, z + radius * sin(a) * aspect)
            for a in (phase + tau * i / sides for i in range(sides))]


def join(color, low, high):
    for i in range(len(low)):
        quad(color, low[i - 1], high[i - 1], high[i], low[i])


def cap(color, points, center, top):
    for i in range(len(points)):
        p, q = points[i - 1], points[i]
        tri(color, center, q if top else p, p if top else q)


def drum(color, x, y, z, r, h, top=None, sides=16, aspect=1):
    if top is None:
        top = r
    a = ring(x, y, z, r, sides, aspect=aspect)
    b = ring(x, y + h, z, top, sides, aspect=aspect)
    join(color, a, b)
    cap(color, b, (x, y + h, z), True)
    cap(color, a, (x, y, z), False)


def block(color, x, y, z, w, h, d, angle=0):
    def corners(v):
        return [(x + a * cos(angle) - b * sin(angle), v, z + a * sin(angle) + b * cos(angle))
                for a, b in ((w/2, d/2), (-w/2, d/2), (-w/2, -d/2), (w/2, -d/2))]
    a, b = corners(y - h/2), corners(y + h/2)
    join(color, a, b)
    quad(color, *a)
    quad(color, *reversed(b))


def stone(color, x, y, z, r, h, aspect=0.85, sides=7):
    phase = rng.random()
    base = ring(x, y - h * 0.43, z, 0.76 * r, sides, phase, aspect)
    mid = ring(x, y, z, r, sides, phase, aspect)
    top = ring(x + 0.1 * r, y + h * 0.38, z, r * 0.7, sides, phase, aspect)
    join(color, base, mid)
    join(color, mid, top)
    cap(color, top, (x, y + h * 0.49, z), True)
    cap(color, base, (x, y - h * 0.51, z), False)


def terrain():
    angles = [tau * i / 30 for i in range(30)]
    outline = [4.1 + rng.uniform(-0.15, 0.32) for i in angles]

    def contour(scale, y, jitter):
        return [(cos(a) * r * scale, y + rng.uniform(-jitter, jitter), sin(a) * r * scale * 0.89)
                for a, r in zip(angles, outline)]

    last = contour(1, 0, 0)
    cap("meadow", last, (0, 0, 0), True)
    for color, scale, y, jitter in (("fern", 1.01, -0.21, 0.07), ("moss", 0.97, -0.36, 0.09),
                                    ("granite", 0.97, -0.8, 0.17), ("basalt", 0.84, -1.4, 0.27),
                                    ("deep", 0.55, -1.98, 0.28), ("slate", 0.3, -2.35, 0.24)):
        layer = contour(scale, y, jitter)
        join(color, layer, last)
        last = layer
    cap("night", last, (0, -2.72, 0), False)
    for a in angles:
        x, z = 3.78 * cos(a), 3.36 * sin(a)
        y = rng.uniform(-1.22, -0.73)
        r = rng.uniform(0.35, 0.7)
        stone(rng.choice(["basalt", "granite", "deep"]), x, y, z, r, -y * 1.55)
        if rng.random() < 0.32:
            stone("granite", 1.19*x, y - 0.78, 1.19*z, r * 0.32, 0.4)
    for i in range(120):
        x, z = rng.uniform(-3.9, 3.9), rng.uniform(-3.1, 3.1)
        if x*x + z*z * 1.29 > 15 or abs(x) < 1:
            continue
        r = rng.uniform(0.02, 0.08)
        drum(rng.choice(["fern", "fern", "meadow", "gold", "ivory"]), x, -0.02, z, r, r*2.7, 0.005, 5)
    # Stepping stones and a low fence around the lookout.
    for i in range(12):
        z = 0.31 + i * 0.26
        x = -0.83 + 0.44 * sin(i * 0.42)
        stone("sand" if i % 3 else "chalk", x, 0, z, 0.29, 0.12, 0.52)
    for j in range(2):
        for i in range(6):
            a = (2.03 if j else -0.6) + i * 0.18
            x, z = 3.7 * cos(a), 3.33 * sin(a)
            block("timber", x, 0.17, z, 0.11, 0.42, 0.11, a)
            if i:
                for y in (0.13, 0.30):
                    block("oak", 3.68*cos(a-0.09), y, 3.31*sin(a-0.09), 0.06, 0.07, 0.65, a-0.09)
    write("SkyIsland")


def tower():
    def band(color, y, r, h, top=None, n=24):
        drum(color, 0, y, 0, r, h, top, n)

    band("basalt", -0.05, 1.05, 0.22, 1)
    band("slate", 0.17, 0.98, 0.14)
    for i in range(5):
        band("ivory" if i % 2 == 0 else "coral", 0.31 + i*0.56, 0.9 - i*0.055, 0.56, 0.845 - i*0.055)
    band("red", 3.11, 0.69, 0.08)
    band("slate", 3.19, 0.68, 0.24, 1.01)
    band("brass", 3.43, 1.02, 0.07)
    band("night", 3.5, 1.04, 0.09)
    band("coral", 3.59, 0.62, 0.22)
    band("brass", 3.81, 0.65, 0.07)
    band("night", 3.88, 0.62, 0.07)
    join("glass", ring(0, 3.95, 0, 0.564, 12), ring(0, 4.65, 0, 0.564, 12))
    for i in range(12):
        a = i*tau/12
        drum("night", 0.564*cos(a), 3.94, 0.564*sin(a), 0.036, 0.75, sides=7)
    for i in range(24):
        a = i*tau/24
        drum("slate", 0.97*cos(a), 3.59, 0.97*sin(a), 0.025, 0.38, sides=6)
        for y in (3.74, 3.96):
            block("night", 0.962*cos(a+tau/48), y, 0.962*sin(a+tau/48), 0.044, 0.045, 0.272, a+tau/48)
    band("slate", 4.65, 0.73, 0.1)
    band("red", 4.75, 0.82, 0.08)
    band("coral", 4.83, 0.83, 0.39, 0.22)
    band("brass", 5.22, 0.22, 0.09, 0.13)
    band("night", 5.31, 0.047, 0.49)
    stone("brass", 0, 5.8, 0, 0.08, 0.15)
    block("slate", 0, 0.71, 0.855, 0.51, 0.95, 0.12)
    block("oak", 0, 0.68, 0.93, 0.39, 0.86, 0.06)
    block("brass", 0.12, 0.67, 0.98, 0.07, 0.07, 0.06)
    for i in range(3):
        block("stone", 0, i*0.092, 1.32-i*0.165, 0.72, 0.16, 0.215)
    for a, y in [(0, 0.64), (0, 1.71), (0, 2.72), (tau/4, 1.71), (tau/4, 2.72), (tau/2, 1.71)]:
        r = 0.933 - y * 0.1
        for color, depth, width, height in (("night", 0, 0.12, 0.34), ("window", 0.026, 0.13, 0.24)):
            block(color, (r+depth)*cos(a), y, (r+depth)*sin(a), width, height,
                  0.26 if color == "night" else 0.17, a)
    write("Lighthouse")


def garden():
    for x, z, h in [(-3, 0.3, 1.8), (-2.45, -1.1, 2.3), (-2.78, 1.24, 1.36), (0.6, -2.5, 1.74),
                    (2, -1.92, 2.52), (2.91, -1.2, 1.73), (3.12, -0.1, 1.05), (-1.9, 1.62, 0.83)]:
        drum("timber", x, 0, z, h*0.047, h*0.47, sides=7)
        for i, key in enumerate(("pine", "leaf", "mint")):
            drum(key, x, h*(0.2+0.19*i), z, h*(0.24-0.04*i), h*0.44, 0.006, sides=9)
    for i in range(42):
        a = rng.random() * tau
        r = rng.uniform(2.84, 3.8)
        x, z = r * cos(a), r * sin(a) * 0.88
        if z < 0 or x < -1.5 or x > 2.6:
            size = rng.uniform(0.09, 0.35)
            stone(rng.choice(["leaf", "mint", "moss", "stone"]), x, 0.06, z, size, size*1.6)
    write("PineGrove")


def water():
    drum("water", 1.22, 0.001, 2.14, 1.23, 0.018, aspect=0.71)
    block("water", 1.25, 0, 3.13, 1.03, 0.056, 1.75)
    for i in range(11):
        x = 0.75 + i * 0.099
        z = 3.99 + rng.uniform(-0.04, 0.04)
        h = rng.uniform(1.12, 2.38)
        block("aqua" if i % 3 == 2 else "water", x, 0.023-h/2, z, 0.112, h, 0.19)
        block("foam", x, 0.03, z-0.1, 0.114, 0.028, rng.uniform(0.09, 0.36))
        for j in range(2):
            stone("aqua" if j else "foam", x, -h - 0.32 - j*0.36, z, 0.048, 0.16)
    for i in range(22):
        block("aqua" if i % 3 else "foam", rng.uniform(0.52, 1.96), 0.03,
              rng.uniform(1.78, 2.55), rng.uniform(0.06, 0.24), 0.01, 0.028)
    for i in range(11):
        block("oak" if i%2 else "timber", 0.38 + i * 0.17, 0.147, 2.99, 0.154, 0.076, 0.64)
    for x in (0.47, 2.02):
        for z in (2.74, 3.24):
            drum("timber", x, -0.14, z, 0.071, 0.54, sides=8)
            drum("brass", x, 0.36, z, 0.075, 0.032, sides=8)
    write("Cascade")


def clouds():
    for x, y, z, r in [(-5.3, 1.78, -1.3, 0.87), (3.48, 2.46, -3.4, 0.72),
                       (-4.65, -1.6, 2.7, 0.5), (5.82, 0.41, 0.63, 0.44)]:
        for i, (dx, dy, size) in enumerate([(-1, 0, 0.54), (-0.15, 0.19, 0.78), (0.74, 0.05, 0.52), (1.33, 0, 0.29)]):
            stone("cloud", x + dx*r, y + dy*r, z-0.32*dx*r, r*size, r*size*1.2, 0.81, 9)
    write("Clouds")


if __name__ == "__main__":
    OUTPUT.mkdir(exist_ok=True, parents=True)
    terrain()
    tower()
    garden()
    water()
    clouds()
    # Reusable one-meter, half-opacity pane facing positive Z.
    quad("pane", (-0.5, -0.5, 0), (0.5, -0.5, 0), (0.5, 0.5, 0), (-0.5, 0.5, 0))
    write("Glass")
