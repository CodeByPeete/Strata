"""Rebuild the original rink and synthesized arcade cues using Python 3."""
import math
import random
import struct
import wave

from . import BuildIsland as mesh

def arc(color, x, radius, start=0, end=math.tau, width=.042):
    steps = 80
    for i in range(steps):
        def point(j, r):
            a = start + (end - start) * j / steps
            return (x + math.cos(a) * r, .014, math.sin(a) * r)
        mesh.quad(color, point(i, radius), point(i+1, radius),
                  point(i+1, radius+width), point(i, radius+width))


def rink():
    block = mesh.block
    for y, h, w, d, color in [(-.93, .4, 15.9, 9.65, "night"), (-.7, .07, 16.4, 9.95, "window"),
                               (-.39, .58, 16.7, 10.1, "rim"), (-.055, .11, 16.5, 9.9, "slate"),
                               (-.06, .126, 16, 9.2, "ice")]:
        block(color, 0, y, 0, w, h, d)
    arc("window", 0, 1.65)
    arc("trim", 0, 1.78, width=.025)
    arc("window", 0, .64, width=.025)
    for i in range(-10, 11):
        block("window", 0, .009, .435*i, .044, .008, .22)
    for side, color in [(-1, "aqua"), (1, "pearl")]:
        arc(color, 7.5*side, 2.67, (side*.5)*math.pi, (1+side*.5)*math.pi)
        for i in range(4):
            for direction in [-1, 1]:
                block("trim", (2.65+i*.42)*side, .009, .18*direction, .09, .008, .46,
                      .62*side*direction)
        block("night", side*8.01, .04, 0, .98, .15, 3.64)
        for i in range(-5, 6):
            block(color, side*8.01, .124, i*.31, .75, .02, .055)
        for z in [-1, 1]:
            for y, h, thickness, mat in [(.15, .34, .58, "night"), (.345, .06, .61, color),
                                         (.425, .13, .57, "slate"), (.5, .04, .08, color)]:
                block(mat, side*3.96, y, 4.77*z, 7.84, h, thickness)
                block(mat, side*7.81, y, 3.19*z, thickness, h, 2.84)
            for x in [7.85, .01]:
                mesh.drum("night", side*x, 0, z*4.77, .39, .54, .33, 12)
                mesh.drum(color, side*x, .54, z*4.77, .19, .028, sides=12)
            mesh.drum("rim", 7.8*side, 0, z*1.77, .34, .69, .27, 16)
            mesh.drum(color, 7.8*side, .69, z*1.77, .23, .052, sides=16)
            for i in range(15):
                block(color, side*(.5+.47*i), .53, 4.92*z, .24, .025, .04)
            for i in range(7):
                block("rim", side*(1+i), -.42, z*5.09, .62, .52, .13)
                block(color, side*(1+i), -.42, z*5.17, .4, .05, .025)
    mesh.write("Arena")


def skyline():
    rng = random.Random(37)
    for iz in range(-6, 6):
        for ix in range(-9, 10):
            x = ix * 2.45 + rng.uniform(-.45, .45)
            z = iz * 2.35 + rng.uniform(-.5, .5)
            if abs(x) < 9 and abs(z) < 5.9:
                continue
            h = rng.uniform(-8, -1.6)
            mesh.block(rng.choice(["canal", "tower", "night"]), x, h-6, z, 1.58, 12, 1.52)
            mesh.block("trim", x, h, z, 1.59, .08, 1.53)
            mesh.block("rim", x, h+.16, z, 1.24, .25, 1.11)
            if rng.random() < .26:
                mesh.block("window", x, h+.49, z, .04, 1.1, .04)
                mesh.block("pearl", x, h+1.06, z, .08, .08, .08)
            for j in range(4):
                if rng.random() < .65:
                    mesh.block(rng.choice(["aqua", "window", "pearl", "foam"]), x-.27, h-.35-j*.44,
                               z+.77, rng.choice([.2, .8]), .065, .018)
    mesh.write("Skyline")


def striker():
    for y, radius, top, height, color in [
        (-.22, .45, .5, .06, "night"), (-.16, .5, .5, .055, "cloud"),
        (-.105, .5, .445, .13, "cloud"), (.025, .443, .37, .04, "trim"),
        (.065, .37, .33, .05, "cloud"), (.115, .29, .23, .17, "night"),
        (.285, .23, .255, .038, "cloud"), (.323, .255, .21, .03, "cloud")]:
        mesh.drum(color, 0, y, 0, radius, height, top, 36)
    mesh.write("Striker")


def cue(directory, name, notes, duration, glide):
    frames = []
    rate = 48000
    for hz in notes:
        for i in range(int(rate * duration)):
            t = i / rate
            env = min(t * 500, 1) * (1 - t/duration)**2
            phase = math.tau * hz * (t + .5 * glide * t*t/duration)
            value = env * (math.sin(phase) + .25 * math.sin(phase*2.002))
            frames.append(struct.pack("<h", int(value*18900)))
    with wave.open(str(directory / (name + ".wav")), "wb") as file:
        file.setparams((1, 2, rate, 0, "NONE", ""))
        file.writeframes(b"".join(frames))


def build(root):
    mesh.rng.seed(24)
    mesh.OUTPUT = root / "Models"
    mesh.OUTPUT.mkdir(parents=True)
    sounds = root / "Audio"
    sounds.mkdir()
    mesh.palette.update({
        "ice": "1a344c", "rim": "131e33", "night": "0a1228", "slate": "395169",
        "window": "397fa3", "aqua": "19f5ef", "pearl": "ff3465", "foam": "ffcb56",
        "cloud": "c0e8ff", "canal": "0c1027", "tower": "192040", "trim": "365372",
    })
    rink()
    skyline()
    striker()
    cue(sounds, "Tap", [370], .095, -.78)
    cue(sounds, "Serve", [523, 784], .1, .21)
    cue(sounds, "Goal", [523, 659, 784, 1047], .118, .018)
