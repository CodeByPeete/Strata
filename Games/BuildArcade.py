"""Rebuild original arcade models and sound effects into a new output directory."""
import argparse
from math import cos, exp, pi, sin, sqrt, tau
from pathlib import Path
import random
import struct
import sys
import tempfile
import wave

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from Tools import BuildIsland as mesh, BuildDriftglass

block, drum, stone = mesh.block, mesh.drum, mesh.stone
rng = random.Random(37)


def ellipsoid(color, x, y, z, width, height, depth, sides=10, lean=0):
    """Flat-shaded oval, tapered from pole to pole."""
    last = None
    for i in range(-2, 3):
        a = i * pi / 6
        row = mesh.ring(x + lean * sin(a), y + height * sin(a), z, width * cos(a),
                        sides, aspect=depth / width)
        if last:
            mesh.join(color, last, row)
        else:
            mesh.cap(color, row, (x - lean, y - height, z), False)
        last = row
    mesh.cap(color, last, (x + lean, y + height, z), True)


def tile(color, y, r, h):
    # Chamfer all eight corners, including the top rim.
    def octagon(radius, level):
        inset = radius * 0.78
        return [(x, level, z) for x, z in (
            (radius, inset), (inset, radius), (-inset, radius), (-radius, inset),
            (-radius, -inset), (-inset, -radius), (inset, -radius), (radius, -inset))]

    base = octagon(r, y)
    rim = octagon(r, y + h * 0.8)
    top = octagon(r * 0.94, y + h)
    mesh.join(color, base, rim)
    mesh.join(color, rim, top)
    mesh.cap(color, top, (0, y + h, 0), True)
    mesh.cap(color, base, (0, y, 0), False)


def rabbit():
    for side in (-1, 1):
        ellipsoid("ivory", side * 0.135, 0.072, 0.065, 0.115, 0.078, 0.154)
        ellipsoid("ivory", side * 0.13, 0.93, -0.035, 0.095, 0.315, 0.074, lean=0.075 * side)
        ellipsoid("petal", side * 0.137, 0.97, 0.004, 0.064, 0.228, 0.048, lean=0.050 * side)
        ellipsoid("ink", side * 0.136, 0.688, 0.234, 0.037, 0.05, 0.032)
        ellipsoid("ivory", side * 0.136, 0.705, 0.262, 0.011, 0.013, 0.008)
        ellipsoid("peach", side * 0.188, 0.62, 0.207, 0.058, 0.026, 0.021)
        ellipsoid("indigo", side * 0.211, 0.34, 0, 0.082, 0.142, 0.086, lean=-0.046 * side)
        ellipsoid("ivory", side * 0.246, 0.24, 0.03, 0.063, 0.084, 0.078)
    ellipsoid("ivory", 0, 0.65, 0, 0.322, 0.276, 0.267, sides=16)
    ellipsoid("rose", 0, 0.643, 0.266, 0.029, 0.019, 0.013)
    ellipsoid("ivory", 0, 0.22, -0.251, 0.119, 0.11, 0.107)
    drum("indigo", 0, 0.14, 0, 0.262, 0.28, 0.189, 12, 0.89)
    drum("ochre", 0, 0.385, 0, 0.228, 0.072, 0.247, 12)
    ellipsoid("ochre", -0.05, 0.34, 0.217, 0.065, 0.122, 0.031, lean=0.048)
    mesh.write("Pip")


def stepping_stones():
    tile("shale", -0.5, 0.475, 0.38)
    tile("sand", -0.14, 0.481, 0.14)
    for i in range(4):
        a = i * pi / 2
        block("gold", 0.15 * cos(a), 0.005, 0.15 * sin(a), 0.11, 0.01, 0.11, pi / 4)
    mesh.write("Step")
    tile("fern", -0.505, 0.475, 0.38)
    tile("moss", -0.14, 0.481, 0.14)
    for i in range(5):
        a = i * tau / 5
        ellipsoid("petal", 0.137 * cos(a), 0.103, 0.137 * sin(a), 0.113, 0.084, 0.11, sides=6)
    ellipsoid("gold", 0, 0.135, 0, 0.104, 0.097, 0.104, sides=7)
    for x, z in [(-0.219, 0.17), (0.214, -0.17)]:
        stone("fern", x, 0.057, z, 0.141, 0.11, 0.6)
    mesh.write("Blossom")
    tile("rose", -0.493, 0.473, 0.36)
    tile("gold", -0.144, 0.478, 0.144)
    for i in range(8):
        a = i * tau / 8
        block("cream", 0.264 * cos(a), 0.007, 0.264 * sin(a), 0.134, 0.012, 0.048, a)
    drum("cream", 0, 0.001, 0, 0.14, 0.02, 0.122, 12)
    mesh.write("Sun")
    for x in (-0.38, 0.38):
        for z in (-0.38, 0.38):
            block("cream", x, 0.02, z, 0.115, 0.05, 0.115, pi / 4)
    mesh.write("Guide")


def garden():
    # A shallow moss-lined pond. Frame the board with paired cherry trees and a shrine.
    block("pond", 0, -0.52, 0, 36, 0.18, 30)
    for _ in range(335):
        x, z = rng.uniform(-9, 9), rng.uniform(-7, 7)
        block("ripple", x, -0.424, z, rng.uniform(0.06, 0.53), 0.005, 0.018)
    for side in (-1, 1):
        for z in range(-5, 6):
            x = side * rng.uniform(4.6, 6.9)
            stone("moss", x, -0.36, z, rng.uniform(1, 1.6), 0.9, sides=10)
            for _ in range(3):
                stone("shale", x + rng.uniform(-0.53, 0.53), 0.048, z + rng.random() * 0.5,
                      rng.uniform(0.2, 0.67), rng.uniform(0.34, 0.81))
        for row in (-1, 1):
            x, z = side * 5.61, row * 4.12
            drum("bark", x, -0.25, z, 0.26, 2.45, 0.16, 8)
            for dx in (-0.57, 0.57):
                drum("bark", x + dx, 1.42, z, 0.108, 0.84, 0.07, 8)
                block("bark", x + dx * 0.5, 1.45, z, abs(dx), 0.135, 0.135)
            for _ in range(18):
                dx, dz = rng.uniform(-1.3, 1.3), rng.uniform(-1.2, 1.2)
                y = 2.77 - (dx * dx + dz * dz) * 0.33 + rng.uniform(-0.18, 0.19)
                color = "sakura" if y > 2.35 else "rose"
                stone(color, x + dx, y, z + dz, rng.uniform(0.68, 1.14), 0.98, sides=8)
        x, z = side * 3.85, -2.58
        drum("shale", x, -0.52, z, 0.29, 1.02, 0.161, 8)
        drum("sand", x, 0.5, z, 0.37, 0.1, 0.399, 8)
        drum("pearl", x, 0.6, z, 0.28, 0.4, sides=8)
        drum("shale", x, 1, z, 0.5, 0.28, 0.1, 8)
        drum("gold", x, 1.28, z, 0.108, 0.16, 0.03, 8)
        for k in range(4):
            a = k * pi / 2
            drum("bark", x + 0.254 * cos(a), 0.6, z + 0.254 * sin(a), 0.035, 0.4, sides=5)
        for _ in range(19):
            x = side * rng.uniform(3.2, 4.8)
            z = rng.uniform(-3.85, 3.85)
            r = rng.uniform(0.124, 0.31)
            drum("fern", x, -0.414, z, r, 0.026, sides=9)
            if r > 0.26:
                stone("petal", x, -0.31, z, 0.108, 0.137)
        x = side * 1.26
        drum("rose", x, -0.44, -4.43, 0.111, 1.97, sides=12)
        drum("ink", x, -0.44, -4.43, 0.127, 0.58, sides=12)
        drum("gold", x, 0.135, -4.43, 0.131, 0.057, sides=12)
    block("rose", 0, 1.51, -4.43, 3.65, 0.18, 0.21)
    block("rose", 0, 1.11, -4.43, 3.16, 0.12, 0.21)
    block("shale", 0, 1.67, -4.43, 3.79, 0.17, 0.37)
    block("gold", 0, 1.31, -4.35, 0.23, 0.36, 0.15)
    for z in (-5.85, 5.85):
        for x in range(-5, 6):
            stone("fern", x, -0.19, z, rng.uniform(0.95, 1.26), 0.85)
            stone("moss", x + 0.2, 0.13, z, rng.uniform(0.55, 1.04), 0.65)
    mesh.write("Garden")
    ellipsoid("ivory", 0, 0, 0, 0.091, 0.045, 0.236)
    ellipsoid("orange", -0.02, 0.019, 0.095, 0.08, 0.031, 0.113)
    ellipsoid("orange", 0.026, 0.017, -0.095, 0.056, 0.028, 0.064)
    for side in (-1, 1):
        block("ivory", side * 0.043, 0.005, -0.227, 0.058, 0.021, 0.145, side * 0.58)
        block("orange", side * 0.092, 0.006, -0.028, 0.077, 0.022, 0.058, side * 0.4)
    mesh.write("Koi")


def kite():
    # Deform a swept wing in plan view. Nose points toward local -Z.
    for sign in (-1, 1):
        for i, (start, end) in enumerate([(0.0, 0.47), (0.47, 0.55), (0.55, 0.85), (0.85, 1.0)]):
            def section(t):
                x = sign * (0.185 + 1.56 * t)
                front, back = -0.912 + 1.461 * t, 0.43 + 0.455 * t
                y = 0.033 + 0.052 * t + max(0, t - 0.85) * 0.99
                return [(x, y, front), (x, y + 0.09, front * 0.59 + back * 0.41),
                        (x, y, back), (x, y - 0.075, (front + back) / 2)]
            first, second = section(start), section(end)
            if sign > 0:
                first, second = second, first
            mesh.join(["amber", "cream", "vermilion", "night"][i], first, second)
        x = sign * 0.593
        ellipsoid("night", x, 0.088, 0.364, 0.166, 0.15, 0.605)
        ellipsoid("cream", x, 0.112, 0.235, 0.164, 0.152, 0.533)
        ellipsoid("window", x, 0.094, 0.93, 0.122, 0.093, 0.076)
        block("signal", sign * 1.742, 0.234, 0.715, 0.052, 0.045, 0.35)
        for j in range(4):
            block("night", sign * 0.994, 0.143, 0.102 + j * 0.071, 0.183, 0.02, 0.029, sign * 0.6)
    ellipsoid("cream", 0, 0.077, 0, 0.277, 0.25, 1.392, sides=14)
    ellipsoid("vermilion", 0, 0.145, 0.01, 0.281, 0.227, 0.944)
    ellipsoid("window", 0, 0.307, -0.272, 0.192, 0.182, 0.467)
    ellipsoid("night", 0, 0.083, 0.945, 0.17, 0.148, 0.361)
    ellipsoid("window", 0, 0.075, 1.29, 0.122, 0.093, 0.061)
    for i in range(3):
        block("cream", 0, 0.279 + 0.12 * i, 0.59 + 0.109 * i, 0.061, 0.15, 0.51 - 0.1 * i)
    block("vermilion", 0, 0.664, 0.91, 0.06, 0.14, 0.265)
    mesh.write("Kite")


def arch():
    def hoop(key, a, r, length, width, depth):
        x, y = cos(a) * r, sin(a) * r
        low = [(x + u * cos(a) - v * sin(a), y + u * sin(a) + v * cos(a), -depth)
               for u, v in [(width, length), (-width, length), (-width, -length), (width, -length)]]
        high = [(x, y, depth) for x, y, _ in low]
        mesh.join(key, high, low)
        mesh.quad(key, *high)
        mesh.quad(key, *reversed(low))

    for i in range(32):
        a = tau * i / 32
        hoop("night", a, 2.96, 0.304, 0.146, 0.155)
        hoop("signal", a, 2.84, 0.291, 0.072, 0.186)
        if i % 4:
            hoop("amber", a, 3.036, 0.269, 0.12, 0.179)
        else:
            hoop("cream", a, 3.172, 0.194, 0.226, 0.22)
    mesh.write("Hoop")


def sunset():
    # Horizontal slices cut from a disc. The lower bands widen as the sun rises.
    for i in range(80):
        a, b = i / 40 - 1, (i + 1) / 40 - 1
        if a < -0.06 and i % 6 == 1:
            continue
        r, s = sqrt(1 - a * a), sqrt(1 - b * b)
        color = "sun" if a > -0.06 else "ember"
        mesh.quad(color, (-r, a, 0), (r, a, 0), (s, b, 0), (-s, b, 0))
    mesh.write("Sunset")
    for x, y, w in [(-90, 35, 29), (81, 24, 49), (-13, 49, 16), (-35, 13, 18),
                    (103, 50, 26), (-116, 51, 35), (-23, 18, 19), (57, 14, 33)]:
        for i in range(3):
            block("sun", x + i * w * 0.28, y - i * 0.67, -170, w / (1 + i), 0.83 - i * 0.25, 0.31)
    mesh.write("Cirrus")
    for _ in range(94):
        r = rng.uniform(0.048, 0.19)
        x, y = rng.uniform(-155, 155), rng.uniform(8, 84)
        if abs(x - 28) > 31:
            block("cream", x, y, -167, r, r * 2.9, r)
            block("cream", x, y, -167, r * 2, r * 0.84, r)
    mesh.write("Stars")


def coast():
    # Repeatable 72 m islands and coastal marker lights outside the flight corridor.
    block("ocean", 0, -0.67, 0, 320, 1, 72)
    for _ in range(112):
        x, z = rng.uniform(-23, 23), rng.uniform(-35.8, 35.8)
        block("wave" if abs(x) > 5 else "foam", x, -0.16, z,
              rng.uniform(0.25, 1.83), 0.008, rng.uniform(0.05, 0.18))
    for side in (-1, 1):
        for i in range(17):
            x = (1 + i % 3) * side * rng.uniform(13, 22)
            z = rng.uniform(-29, 29)
            r, h = rng.uniform(2, 4.8), rng.uniform(4.6, 21)
            base = mesh.ring(x, -0.21, z, 1.32 * r, 7, phase=i)
            for key, t, f in [("blackrock", 0.35, 1), ("basalt", 0.57, 0.91),
                              ("slate", 0.66, 0.86), ("basalt", 0.9, 0.73), ("copper", 1, 0.64)]:
                tip = mesh.ring(x, h * t, z, r * f, 7, phase=i)
                mesh.join(key, base, tip)
                base = tip
            mesh.cap("copper", tip, (x, h + 0.001, z), True)
        for j in range(6):
            x = side * 8.6
            z = -30 + 12 * j
            drum("night", x, -0.4, z, 0.53, 0.62, 0.32, 8)
            drum("slate", x, 0.205, z, 0.12, 2.1, sides=6)
            drum("window", x, 2.3, z, 0.138, 0.97, sides=6)
            drum("night", x, 3.27, z, 0.156, 0.171, sides=6)
            stone("foam", x, -0.155, z, 1.05, 0.069)
    mesh.write("Coast")


def courier():
    # The body and feet are drawn independently so that a locked physics box
    # can keep the same contact patch throughout the walk cycle.
    ellipsoid("amber", 0, -0.043, 0, 0.278, 0.29, 0.222)
    block("iron", 0, -0.174, 0, 0.53, 0.077, 0.32)
    block("window", 0, -0.174, 0.18, 0.108, 0.062, 0.065)
    ellipsoid("cream", 0, 0.24, 0, 0.398, 0.318, 0.325, sides=14)
    ellipsoid("iron", 0, 0.23, 0.174, 0.336, 0.219, 0.23, sides=14)
    for side in (-1, 1):
        block("window", side * 0.122, 0.245, 0.389, 0.069, 0.141, 0.044)
        ellipsoid("amber", side * 0.37, 0.223, 0, 0.061, 0.146, 0.124)
        ellipsoid("iron", side * 0.291, -0.053, 0, 0.063, 0.18, 0.078, lean=-0.058 * side)
        ellipsoid("cream", side * 0.326, -0.173, 0.041, 0.091, 0.092, 0.096)
    drum("iron", 0, 0.49, 0, 0.024, 0.2, sides=6)
    ellipsoid("signal", 0, 0.712, 0, 0.063, 0.063, 0.063)
    block("coral", 0, 0.017, 0, 0.51, 0.092, 0.494)
    block("coral", 0, -0.011, -0.4, 0.172, 0.082, 0.442)
    mesh.write("Courier")
    ellipsoid("iron", 0, 0.025, 0, 0.091, 0.196, 0.113)
    ellipsoid("amber", 0, -0.047, 0.023, 0.119, 0.097, 0.163)
    mesh.write("Boot")


def gearbox():
    block("graphite", 0, -0.024, 0, 0.962, 0.862, 0.92)
    block("iron", 0, 0.367, 0, 1, 0.265, 1)
    block("steel", 0, 0.442, 0, 0.999, 0.118, 1.004)
    block("iron", 0, -0.39, 0, 0.994, 0.205, 0.984)
    block("brass", 0, -0.339, 0, 0.981, 0.096, 0.996)
    for i in range(-4, 5):
        x = i * 0.106
        block("brass", x, 0.323, 0.503, 0.066, 0.107, 0.012)
        block("steel", x, -0.06, 0.457, 0.007, 0.419, 0.013)
    for side in (-1, 1):
        block("amber", side * 0.445, -0.05, 0.476, 0.076, 0.58, 0.04)
        for y in (-0.206, 0.107):
            ellipsoid("iron", side * 0.445, y, 0.494, 0.013, 0.062, 0.017, 6)
        block("window", side * 0.445, 0.503, 0, 0.019, 0.011, 0.831)
    block("iron", 0, -0.068, 0.474, 0.311, 0.305, 0.039)
    block("window", 0, -0.065, 0.491, 0.206, 0.078, 0.019)
    mesh.write("Platform")

    for i in range(12):
        a = i * tau / 12
        block("amber", cos(a) * 0.405, 0, sin(a) * 0.405, 0.189, 0.128, 0.121, a)
        block("brass", cos(a) * 0.283, 0, sin(a) * 0.283, 0.194, 0.139, 0.177, a)
        if i % 3 == 0:
            block("amber", cos(a) * 0.175, 0, sin(a) * 0.175, 0.261, 0.143, 0.074, a)
    drum("brass", 0, -0.092, 0, 0.105, 0.184, sides=10)
    mesh.write("Gear")

    block("iron", 0, -0.17, 0, 0.845, 0.132, 0.731)
    drum("iron", 0, -0.17, 0, 0.039, 1.69, sides=6)
    for i in range(3):
        drum("graphite", 0, 0.237 + i * 0.39, 0, 0.166, 0.235, sides=6)
        drum("window", 0, 0.318 + i * 0.39, 0, 0.178, 0.065, sides=6)
    ellipsoid("signal", 0, 1.551, 0, 0.159, 0.159, 0.159)
    mesh.write("Relay")


def skyline():
    for i in range(38):
        x = i * 4.5 - 45
        y = rng.uniform(-5.41, 5.29)
        z = rng.uniform(-31, -25)
        block("distant", x, y - 10, z, 5.12, 20, 6)
        for a in range(-2, 3):
            block("pearl", x + a * 0.87, y - 0.77, z + 3.004, 0.23, 0.356, 0.036)
        drum("distant", x, y, z, 0.4, rng.uniform(1, 4), 0.301, 7)
    for x in range(-12, 91, 6):
        h = rng.uniform(0, 4.15)
        drum("graphite", x, -12, -9, 2.11, h + 12, 1.374, 12)
        drum("iron", x, h, -9, 1.692, 0.407, sides=12)
        drum("steel", x, h + 0.407, -9, 1.41, 0.715, 0.528, 12)
        drum("graphite", x, h + 1.12, -9, 0.375, 2.24, 0.282, 9)
        for j in range(4):
            drum("iron", x, h + 1.846 + j * 0.441, -9, 0.413, 0.151, sides=9)
        for j in range(3):
            drum("brass", x, h - j - 1.03, -9, 1.55, 0.094, sides=12)
        for j in range(5):
            a = -pi * 0.3 + j * 0.47
            block("pearl", x + 1.425 * sin(a), h - 0.624, -9 + 1.425 * cos(a), 0.192, 0.413, 0.116, -a)
        block("iron", x + 3, h - 1.723, -9.1, 6.1, 0.318, 0.546)
        for j in range(4):
            stone("vapor", x + 0.16 * j * j, h + 3.75 + j * 0.681, -9, 0.464 + j * 0.224, 1.161)
        # Hanging cable and copper work lights between smoke stacks.
        for j in range(19):
            u = j / 18
            y = -1.279 + 0.923 * (2 * u - 1) ** 2
            if j:
                mesh.quad("iron", (last_x, last_y, -5.3), (x + u * 6, y, -5.3),
                          (x + u * 6, y + 0.038, -5.3), (last_x, last_y + 0.038, -5.3))
            last_x, last_y = x + u * 6, y
            if j % 3 == 2:
                drum("iron", x + u * 6, y - 0.145, -5.3, 0.047, 0.158, sides=6)
                stone("pearl", x + u * 6, y - 0.211, -5.3, 0.132, 0.23)
    for i in range(60):
        x = rng.uniform(-17, 88)
        z = rng.uniform(-5, 6)
        stone("vapor", x, -4.49 + rng.random(), z, rng.uniform(0.94, 1.95), 1.74)
    for _ in range(153):
        r = rng.uniform(0.018, 0.079)
        block("pearl", rng.uniform(-18, 90), rng.uniform(3, 14), -24.85, r, r, r)
    mesh.write("Foundry")


def foundry(sounds):
    mesh.palette.update(iron="162d41", graphite="275270", amber="ffb839", brass="ec8323",
                        window="34f7ed", cream="ffedd3", signal="fff8cd", ember="ffb04a",
                        steel="53849d", distant="38566a", vapor="80b1b8", coral="f44328", pearl="ffcb58")
    courier()
    gearbox()
    skyline()
    tone(sounds / "Spring.wav", [229, 442], 0.245, 2.79)
    tone(sounds / "Collect.wav", [739, 987, 1479], 0.58)
    tone(sounds / "Power.wav", [330, 493, 659, 987, 1318], 1.21)
    tone(sounds / "Drop.wav", [185, 138], 0.57, -0.9)


def tone(path, notes, length, sweep=0):
    rate = 22050
    frames = bytearray()
    for i in range(int(rate * length)):
        t = i / rate
        sample = 0
        for n, frequency in enumerate(notes):
            u = t - n * 0.079
            if u >= 0:
                phase = tau * frequency * (u + sweep * u * u)
                envelope = min(1, u / 0.007, (length - t) / 0.1) * exp(-u * 5.6)
                sample += (sin(phase) + 0.25 * sin(phase * 2.01)) * envelope
        frames.extend(struct.pack("<h", int(8300 * sample)))
    with wave.open(str(path), "wb") as stream:
        stream.setparams((1, 2, rate, 0, "NONE", ""))
        stream.writeframes(frames)


def build(root):
    for game in ["Bloomfold", "Duskwing", "Switchback"]:
        mesh.OUTPUT = root / game / "Models"
        mesh.OUTPUT.mkdir(parents=True)
        sounds = root / game / "Audio"
        sounds.mkdir()
        if game == "Bloomfold":
            mesh.palette.update(ink="282035", indigo="255294", petal="ffadbe", peach="ff8164",
                                rose="e74362", ochre="ff9318", sakura="ff8bae", moss="74c647",
                                sand="ffdda5", shale="3a5a68", pond="168e9b", ripple="51c9c4",
                                cream="fffcdd", orange="ff5a10", bark="75394b")
            rabbit()
            stepping_stones()
            garden()
            tone(sounds / "Hop.wav", [659, 987], 0.26)
            tone(sounds / "Chime.wav", [523, 784, 987, 1047, 1568], 1.25)
            tone(sounds / "Undo.wav", [440, 329], 0.31)
        elif game == "Switchback":
            foundry(sounds)
        else:
            mesh.palette.update(vermilion="ed3212", amber="ff9616", night="18233c", window="22efed",
                                blackrock="272447", basalt="583b71", slate="894673", copper="f27b53",
                                ocean="353969", wave="784e97", foam="ed875e", signal="ffe581",
                                sun="fff096", ember="ffa959")
            kite()
            arch()
            coast()
            sunset()
            tone(sounds / "Pass.wav", [493, 739, 987], 0.53, 0.37)
            tone(sounds / "Miss.wav", [249, 146], 0.58, -0.8)
            tone(sounds / "Launch.wav", [119, 178, 238], 0.68, 2.3)
            tone(sounds / "Arrival.wav", [370, 493, 554, 739, 987, 1108], 1.64)
    BuildDriftglass.build(root / "Driftglass")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("destination", type=Path)
    target = parser.parse_args().destination.resolve()
    if target.exists():
        parser.error("Choose an unused directory")
    with tempfile.TemporaryDirectory(dir=target.parent) as tmp:
        staging = Path(tmp) / "assets"
        build(staging)
        staging.rename(target)
