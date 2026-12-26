"""The sample `wolf-wood`: a clearing at dusk with fog. A herd that flees, wolves that surround, a dog that comes along, and an old wall with a bridge
and two guards. `python3 wolf_wood.py FOLDER`, after `animals.py FOLDER/assets`."""
import json, math, os, random, sys
out = sys.argv[1]; random.seed(11)
A = "0123456789abcdefghjkmnpqrstvwxyz"
E, n = {}, [0]
def add(name, parts, parent=None):
    n[0] += 1
    k = "ww" + A[n[0] // 32 % 32] + A[n[0] % 32] + "wood00"
    E[k] = {"name": name, **({"parent": parent} if parent else {}), "components": parts}
    return k
def r(v): return [round(x, 3) for x in v]
def at(p, yaw=0, scale=None, turn=None):
    t = {"position": r(p)}
    if yaw or turn: t["rotation"] = r(turn or (0, yaw, 0))
    if scale: t["scale"] = r(scale)
    return t
def thing(name, model, p, size, color, turn=None, parent=None, rough=0.9, **parts):
    glow = parts.pop("glow", None)
    m = {"model": model, "color": r(color), "roughness": rough}
    if glow: m["glow"] = glow
    return add(name, {"Transform": at(p, 0, size, turn), "Mesh": m, **parts}, parent)

# Light, sky and fog
add("Evening sun", {"Transform": at((0, 20, 0), turn=(-15, -128, 0)), "Light": {"kind": "sun", "color": [1, 0.66, 0.42], "intensity": 2.6, "shadows": True}})
add("Sky", {"Transform": {}, "Sky": {"top": [0.07, 0.13, 0.27], "horizon": [0.42, 0.40, 0.46], "ground": [0.05, 0.07, 0.07], "strength": 1.25, "clouds": 0.45}})
add("Evening mist", {"Transform": {}, "Fog": {"kind": "mist", "thick": 75, "top": 4.5, "color": [0.72, 0.84, 1], "sun": 0.7, "patches": 1, "swirl": 0.7, "drifts": [0.25, 0, 0.1]}})
add("Night birds", {"Transform": {}, "Sound": {"sound": "night", "repeat": True, "volume": 0.5, "reach": 0}})

# The ground and what grows on it. The wood stands around the clearing, never in it.
add("Ground", {"Transform": {}, "Terrain": {"size": 220, "height": 10, "hills": 42, "level": 56, "seed": 5, "grass": [0.075, 0.085, 0.035]}})
def grow(name, model, count, p, around, **more): add(name, {"Transform": at((p[0], 0, p[1])), "Scatter": {"model": model, "count": count, "around": around, "seed": n[0], **more}})
# The renderer draws 64 lists of plants at most, and a kind of tree takes three of them, so each grove is of one kind.
# Where the sun goes down there are only a few, and the light comes in between them.
RING = [(math.sin(i / 10 * math.tau) * 53, math.cos(i / 10 * math.tau) * 53) for i in range(10)]
for i, p in enumerate(RING): grow(f"Grove {i + 1}", ("oak", "pine", "birch")[i % 3], 7 if i in (6, 7) else 46, p, 23, apart=3.4, clear=1.5, scale=1.05, differs=0.35, solid=True)
grow("Bushes", "bush", 110, (0, 0), 66, apart=2.5, clear=1, differs=0.4, clumps=0.75)
grow("Ferns", "fern", 1200, (0, 0), 62, apart=0.5, clear=0.3, differs=0.3, clumps=0.7)
grow("Tall grass", "tuft", 4800, (0, 0), 46, apart=0.2, clear=0.15, differs=0.4, clumps=0.35)
grow("Low grass", "moss", 3200, (0, 0), 44, clear=0.1, scale=1.25, differs=0.3, clumps=0.35)
grow("Flowers", "flower", 700, (0, 0), 32, apart=0.3, clear=0.3, clumps=0.7)
grow("Fallen leaves", "litter", 1200, (0, 0), 50, clear=0.1)
grow("Stones", "rock", 30, (0, 0), 46, apart=3, clear=1.5, scale=0.5, differs=0.6)

# The old wall: two terraces with a bridge between them, a ramp, and rooms without a roof
STONE = (0.29, 0.28, 0.26); DARK = (0.2, 0.19, 0.18); WOOD = (0.2, 0.13, 0.08)
def stone(name, x, y, z, a, b, c, yaw=0, color=STONE): return thing(name, "cube", (x, y, z), (a, b, c), [v * random.uniform(0.88, 1.12) for v in color], turn=(0, yaw, 0) if yaw else None, rough=0.95)
stone("West terrace", -11, 1.2, -25, 8, 2.4, 8); stone("East terrace", 8, 1.2, -25, 10, 2.4, 8)
thing("Ramp", "cube", (-11, 1.11, -17.9), (3, 0.3, 7.1), STONE, turn=(19.7, 0, 0), rough=0.95)
thing("Bridge", "cube", (-2, 2.32, -25), (10.4, 0.16, 2), WOOD, rough=0.9)
for i in range(12): thing(f"Plank {i + 1}", "cube", (-6.9 + i * 0.89, 2.42, -25), (0.8, 0.04, 2.1), [v * random.uniform(0.9, 1.5) for v in WOOD], turn=(0, random.uniform(-2, 2), 0), Body={"kind": "ghost"})
for s, w in ((-1, "Back"), (1, "Front")): thing(f"{w} rope", "cube", (-2, 3.3, -25 + s * 1.05), (10.2, 0.06, 0.06), WOOD, Body={"kind": "ghost"})
for x in (-7, 3):
    for s in (-1, 1): thing(f"Bridge post", "cylinder", (x, 2.9, -25 + s * 1.05), (0.2, 1.1, 0.2), WOOD)
for i, (x, z, a, c, h) in enumerate([(-15, -20.6, 0.7, 0.7, 4.6), (13, -21, 0.8, 0.8, 5.4), (13, -29, 0.8, 0.8, 3.7), (-14.8, -29, 0.7, 0.7, 5.8)]): stone(f"Pillar {i + 1}", x, h / 2, z, a, h, c)
for i, (x, z, l, yaw, h) in enumerate([(-7.6, -14, 5.2, 0, 2.6), (1.5, -14, 6, 0, 3.1), (9.6, -14.2, 4.4, 4, 1.7), (12.4, -17.4, 5.4, 90, 2.5), (4.4, -17.2, 4.6, 90, 2.2), (-5, -16.6, 4.4, 90, 1.9)]):
    stone(f"Wall {i + 1}", x, h / 2, z, l, h, 0.55, yaw)
    stone(f"Wall top {i + 1}", x + (l / 3.4 if yaw < 45 else 0), h + 0.28, z + (l / 3.4 if yaw >= 45 else 0), l / 2.9, 0.6, 0.55, yaw, DARK)
for i, (x, z, s) in enumerate([(-3, -11.6, 0.8), (6.3, -12, 0.6), (14.6, -14.6, 0.9), (-17, -16.4, 1)]): stone(f"Fallen stone {i + 1}", x, 0.3 * s, z, 1.3 * s, 0.7 * s, 0.9 * s, random.uniform(0, 90))
def torch(name, x, y, z, shadows=False):
    k = thing(name, "cylinder", (x, y, z), (0.09, 1.1, 0.09), WOOD)
    thing("Flame", "sphere", (0, 0.62, 0), (1.9, 0.26, 1.9), (1, 0.45, 0.12), parent=k, glow=7, Body={"kind": "ghost"})
    add("Torch light", {"Transform": at((x, y + 1.0, z)), "Light": {"color": [1, 0.52, 0.22], "intensity": 4.5, "range": 11, **({"shadows": True} if shadows else {})}})
torch("Gate torch", -4.7, 1.7, -13.5, True); torch("Terrace torch", 5.2, 2.95, -21.6); torch("West torch", -13.9, 2.95, -21.6)

# Who lives here
def legged(name, model, p, yaw, scale, hips, stride, takes, **parts):
    k = add(name, {"Transform": at(p, yaw, (scale,) * 3), "Mesh": {"model": f"assets/{model}.glb"}, **parts})
    high, side, front, back = hips
    for s, w in ((-1, "Left"), (1, "Right")):
        for z, part, sign in ((front, "front", s), (back, "back", -s)):
            add(f"{w} {part} leg", {"Transform": at((s * side, high, z)), "Mesh": {"model": f"assets/{model}-{part}.glb"}, "Swing": {"by": [stride * sign, 0, 0], "seconds": takes, "starts": "walks"}}, k)
    return k
def person(name, model, p, yaw, **parts):
    k = add(name, {"Transform": at(p, yaw), "Mesh": {"model": f"assets/{model}.glb"}, **parts})
    for s, w in ((-1, "Left"), (1, "Right")): add(f"{w} leg", {"Transform": at((s * 0.095, 0.80, 0)), "Mesh": {"model": f"assets/{model}-leg.glb"}, "Swing": {"by": [62 * s, 0, 0], "seconds": 0.62, "starts": "walks"}}, k)
    return k
person("Wanderer", "wanderer", (3, 0, 25), 8, Player={"view": "behind", "height": 1.75, "lives": 3, "speed": 3.2, "run": 1.9}, Health={"points": 5, "rest": 0.8})
DEER, WOLF = (0.62, 0.088, -0.25, 0.33), (0.45, 0.09, -0.23, 0.29)
legged("Dog", "dog", (4.6, 0, 26), 0, 0.82, WOLF, 58, 0.32, Creature={"mind": "friend", "side": "dog", "runs": 7, "speed": 2, "every": 0.9}, Health={"points": 8, "rest": 0.5})
herd = [(-6, 3), (-8.4, 0.6), (-3.8, 0.4), (-9.6, 4.4), (-5.4, -2.4), (-2.6, 4.2), (-11, 1.6), (-7.6, 6.2)]
for i, (x, z) in enumerate(herd):
    legged("Stag" if i == 0 else f"Deer {i}", "stag" if i == 0 else "deer", (x, 0, z), random.uniform(0, 360), 1.12 if i == 0 else random.uniform(0.8, 1), DEER, 56, 0.5,
        Creature={"mind": "herd", "side": "deer", "foes": "player, wolves, dog", "speed": 0.9, "runs": 7.4, "sees": 13, "angle": 260, "home": 11, "harm": 0}, Health={"points": 3})
for i, (x, z, yaw) in enumerate([(24, 1, 90), (26, -4, 80), (23.6, -8, 100), (27, 5, 70)]):
    legged(f"Wolf {i + 1}", "wolf", (x, 0, z), yaw, 1.08 if i == 0 else random.uniform(0.9, 1), WOLF, 58, 0.36,
        Creature={"mind": "hunter", "side": "wolves", "foes": "player, dog, deer", "speed": 1.4, "runs": 5.7, "sees": 21, "angle": 180, "hears": 1.3, "home": 15, "forgets": 6,
            "rules": ["health under 0.4: flee", "sees foe: call, chase", "remembers foe: search", "called: look there", "hears noise: look there", "else: stroll"]}, Health={"points": 3})
def guard(name, p, yaw, points, **more):
    person(name, "guard", p, yaw, Creature={"mind": "guard", "side": "wall", "foes": "player, dog", "speed": 1.5, "runs": 4.6, "sees": 13, **more}, Health={"points": 4}, Path={"points": points, "repeat": "back", "pause": 1.4})
guard("Bridge guard", (9, 2.4, -25), 90, [[0, 0, 0], [-6, 0, 0], [-16, 0, 0], [-20, 0, 1.5]])
guard("Gate guard", (-2.4, 0, -12.6), 180, [[0, 0, 0], [8, 0, 0.6], [16.5, 0, -1], [8, 0, 0.6], [-8.5, 0, 0.6]])

# What to do
def moonstone(name, p):
    k = thing(name, "sphere", p, (0.34, 0.46, 0.34), (0.55, 0.8, 1), rough=0.2, glow=2.6, Spin={"turn": [0, 70, 0]}, Pickup={"points": 1})
    add("Its light", {"Transform": {}, "Light": {"color": [0.5, 0.75, 1], "intensity": 1.6, "range": 6}}, k)
moonstone("Moonstone in the clearing", (12.5, 0.9, 4)); moonstone("Moonstone in the ruin", (8.6, 0.9, -17.4)); moonstone("Moonstone on the terrace", (10.5, 3.3, -26.8))
k = thing("Signpost", "cube", (0.6, 0.75, 21.6), (0.12, 1.5, 0.12), WOOD, Sign={"text": "Three moonstones lie in the wolf wood.\nRunning is loud, and the wolves hear it.\nThe guards of the old wall do not like visitors.", "near": 3.2})
thing("Board", "cube", (0, 0.32, 0.6), (8.5, 0.28, 0.6), WOOD, parent=k, Body={"kind": "ghost"})

os.makedirs(out + "/scenes", exist_ok=True)
json.dump({"format": 1, "name": "Wolf Wood"}, open(out + "/project.json", "w"), indent=2)
json.dump({"format": 1, "entities": E}, open(out + "/scenes/clearing.scene.json", "w"), indent=2)
print(len(E), "entities")
