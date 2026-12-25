#!/usr/bin/env python3
"""check_models.py CHECK_MODELS: made-up files as the original port's converters write them. No real one was at hand."""
import json, math, pathlib, random, struct, subprocess, sys, tempfile

text = lambda name: struct.pack("<H", len(name)) + name.encode()
many = lambda items: struct.pack("<I", len(items)) + b"".join(items)
REST = (0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 1, 0, 1)


def face(bones, poses, regions, version=2):
    """regions: (name, [(bone, takes the second pose)], [(picture, pose, pose)])"""
    return (b"XV2F" + struct.pack("<I", version) + many([text(b) for b in bones]) + many([text(f"pose{i}") + b"".join(struct.pack("<13f", *b) for b in p) for i, p in enumerate(poses)])
            + many([text(n) + many([struct.pack("<HB", *b) for b in b_]) + many([struct.pack("<fHH", *p) for p in pictures]) for n, b_, pictures in regions]))


half = 2 ** -0.5
OPEN = [REST, (1, 2, 3, 0, 0, half, half, 2, 0, 0, 1, 0, 1)]  # the second bone: a quarter turn, and twice as long before it
SHUT = [(0, -4, 0, *REST[3:]), (1, 2, 5, 0, 0, -half, -half, 2, 0, 0, 1, 0, 1)]
FACE = face(["lid", "jaw"], [OPEN, SHUT], [("eye", [(0, 0), (1, 1)], [(2, 1, 0), (0, 0, 1)]), ("mouth", [(1, 0)], [(1, 1, 1)]), ("tail", [(1, 0)], [(1, 1, 1)])])
WRONG = {"bone": (face(["a"], [[REST]], [("eye", [(1, 0)], [])]), "it moves a bone that is not there"),
         "pose": (face(["a"], [[REST]], [("eye", [(0, 0)], [(0, 0, 1)])]), "it needs a pose that is not there"),
         "version": (face([], [], [], 1), "it has version 1, not 2"), "kind": (b"XV2X" + FACE[4:], "it is not an .xv2face"), "cut": (FACE[:-1], "it says that it has 1 parts of a kind, which cannot be"),
         "count": (b"XV2F" + struct.pack("<II", 2, 0xFFFFFFFF), "it says that it has 4294967295 parts of a kind, which cannot be"),
         "none": (face(["a"], [[(float("nan"), *REST[1:])]], []), "it has a number that is none")}

TURNS = ((1, 0, 0, 0), (0, 1, 0, 0), (0, 0, 1, 0))  # a bone's rest, without its place


def shapes(version=4, names=("open", "shut", "smile", "jaw"), rules=((3, 0, 0, 1, 1, 20, 20),), moves=((2, 3, 0, 1, 2, 3), (0, 1, 0, 4, 5, 6)), eyes=(0, 1), count=4, stride=32, lips=b"", follow=bytes(0x60)):
    """rules: (shape, how, kind, measure, measure, full, full); moves: (vertex, shape, 0, by). Measures: 0 the jaw alone, 1 the jaw from the head, 2 the lid."""
    rest = lambda bone, beside, place: struct.pack("<HH", bone, beside) + b"".join(struct.pack("<4f", *row) for row in (*TURNS, (*place, 1)))
    data = (b"SZFC" + struct.pack("<I", version) + many([text(n) for n in names]) + many([rest(1, 0xFFFF, (5, 1, 3)), rest(1, 0, (0, 1, 0)), rest(2, 9, (0, 0, 0))])
            + many([struct.pack("<HBBHH2f", *r)[:None if version > 1 else -4] for r in rules]) + many([struct.pack("<4I", 64, count, stride, 8) + many([struct.pack("<IHH3f", *m) for m in moves])]))
    if version > 2:
        data += (b"EXPR" + many([struct.pack("<H", e) for e in eyes]) + many([struct.pack("<H", m) for m in (0xFFFF, 2)]) + struct.pack("<3H", 1, 2, 2) + struct.pack("<8f", *(0, 0, 20, 20) * 2)
                 + many([struct.pack("<5I2f", 64, 4, 12, 32, flags, .5, .5) for flags in (0, 3)]) + many([struct.pack("<6f", 1, 1, 0, 0, 0, 0)] * 3 + [struct.pack("<6f", .5, 0, .1, .2, -.75, 0)]))
    return data + (follow if version == 4 else b"") + lips


BY_LIPS = shapes(lips=b"LIP2" + struct.pack("<IH", 2, 1) + struct.pack("<2f2H", -.2, .4, 2, 3) * 2)
# Both eyes follow with bone 1, seen from the model; 40 degrees to a side and 20 up are the most, by a tenth. The first track has eyes of its own.
FOLLOW = struct.pack("<2H", 0, 0) + struct.pack("<f8f", .5, 1, 0, 0, 1, 2, 0, 0, -2) + struct.pack("<I9f", 0, 1, 0, 0, 0, 1, 0, 0, 0, 1) + struct.pack("<4f", .1, 0, 40, 20)
track = lambda number, frames, moved, weights, looks=(): struct.pack("<II", number, frames) + many([struct.pack("<H", m) for m in moved]) + struct.pack(f"<{len(weights)}f", *weights) + struct.pack(f"<I{len(looks)}f", bool(looks), *looks)
TRACKS = b"TRAK" + many([track(0, 2, (3, 0), (.5, .25, 1, 0), (1, 1, .1, .2, .3, .4, 2, 1, 0, 0, 0, 0)), track(7, 1, (2,), (1,))])
IN_INTRO = shapes(lips=b"LIPS" + struct.pack("<I4f", 2, 0, 0, 0, 0) + TRACKS, follow=FOLLOW)
WRONG_SHAPES = {"it is not an .szface": b"SZFX" + shapes()[4:], "it has version 5, not 1 to 4": shapes(5), "it needs a shape that is not there": shapes(rules=((4, 0, 0, 0, 0, 1, 1),)),
                "it needs a measure that is not there": shapes(rules=((0, 0, 0, 3, 0, 1, 1),)), "it has a rule of an unknown kind": shapes(rules=((0, 0, 3, 0, 0, 1, 1),)),
                "it moves a vertex that is not there": shapes(moves=((4, 0, 0, 0, 0, 0),)), "it has vertices outside the model": shapes(stride=0), "it has a number that is none": shapes(moves=((0, 0, 0, 0, float("nan"), 0),)),
                "its part with the expressions is missing": shapes(3).replace(b"EXPR", b"TRAK"), "it does not say for each expression where the eyes look": shapes(eyes=(0,)), "it ends too early": shapes()[:-1],
                "it does not have the lips for each mouth": shapes(lips=b"LIPS" + bytes(4)), "it has a track without frames or with too many": shapes(lips=b"TRAK" + many([track(0, 0, (0,), ())]))}

with tempfile.TemporaryDirectory() as temp:
    root = pathlib.Path(temp)
    def put(name, data=b""):
        path = root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
    run = lambda *names: subprocess.run([sys.argv[1], temp, *names], capture_output=True, encoding="utf-8", errors="replace", check=True).stdout.splitlines()
    put("Characters/a/Forms/304_x/chara_304_1p.xv2face", FACE)
    for name in ("Characters/a/CHARA_304_D_1P.XV2FACE", "Cache/Rb2Mods/b/Characters/b/chara_012_3p.xv2face", "Cache/Rb2Mods/b/Characters/b/chara_012_2p.xv2face"): put(name, face(["x"], [], []))
    for name, (data, _) in WRONG.items(): put(f"Characters/w/chara_{list(WRONG).index(name):03}_1p.xv2face", data)
    put("Characters/w/face.xv2face", FACE)
    unused = ["a/fur.utfur"]
    for name in unused: put(f"Characters/{name}")
    put("Characters/a/character.json", b"{}")
    lines = run("304_1p", "304_D_1p", "304_2p", "304_D_2p", "012_1p", "012_D_2p", "012_3p", "005_1p")
    looks = [line for line in lines if line.startswith(("eye", "mouth"))]
    rest, turned = "1 0 0 0 0 1 0 0 0 0 1 0 0 {} 0 1", "0 2 0 0 -1 0 0 0 0 0 1 0 1 2 {} 1"
    assert looks == [line for picture, part in (("-1", 0), ("0", 0), ("1", .5), ("2.5", 1), ("9", 1)) for line in (f"eye {picture} lid: " + rest.format(f"{-4 * part:g}"), f"eye {picture} jaw: " + turned.format(f"{5 - 2 * part:g}"))
                     ] + [f"mouth {picture} jaw: " + turned.format(5) for picture in ("-1", "0", "1", "2.5", "9")], looks
    chosen = [line for line in lines if line[0].isdigit() and ": " in line]
    assert chosen == ["304_1p: chara_304_1p.xv2face", "304_D_1p: CHARA_304_D_1P.XV2FACE", "304_2p: chara_304_1p.xv2face", "304_D_2p: CHARA_304_D_1P.XV2FACE", "012_1p: chara_012_2p.xv2face",
                      "012_D_2p: chara_012_2p.xv2face", "012_3p: chara_012_3p.xv2face", "005_1p: none"], chosen
    ignored = [line for line in lines if line.startswith("model_file_ignored")]
    for i, (_, error) in enumerate(WRONG.values()): assert f"model_file_ignored w/chara_{i:03}_1p.xv2face: {error}" in ignored, (error, ignored)
    assert "model_file_ignored w/face.xv2face: its name does not say which model it is for, as chara_304_1p does" in ignored
    assert all(sum(line.startswith(f"model_file_ignored {name}: ") for line in ignored) == 1 for name in unused) and len(ignored) == len(WRONG) + 1 + len(unused), ignored

    glow = {"b/Forms/304_x": b'{"no_glow": [1, 3]}', "b/forms/012": b'{"no_glow": []}', "b/Forms/x_304": b'{"no_glow": [1]}', "b/304_x": b'{"no_glow": [1]}', "b/Forms/305_x": b'{"no_glow": [2, 9]}',
            "b/Forms/306_x": b'{"no_glow": ["2"]}', "b/Forms/307_x": b"{", "b/Forms/308_x": b"{}", "b/Forms/309_x": b"[1]"}
    for name, data in glow.items(): put(f"Characters/{name}/costume_glow.json", data)
    lines = run()
    assert [line for line in lines if line.startswith("no glow")] == ["no glow: 304_1p", "no glow: 304_3p"], lines
    assert sum("costume_glow.json: " in line for line in lines) == 7 and "model_file_ignored b/Forms/305_x/costume_glow.json: no_glow is a list of costumes from 1 to 8" in lines, lines
    for name in glow: (root / f"Characters/{name}/costume_glow.json").unlink()

    # Bones that swing: what they do on the model that check_models makes up, at the end of its way and long after it.
    node = lambda **more: {"root": "A1", "world_damping_location": 0, "world_damping_rotation": 0, "stiffness": 0, "damping": .05, "gravity": [0, -20, 0], **more}
    nodes = {"hangs": node(), "stiff": node(stiffness=1), "follows": node(world_damping_location=1, gravity=[0, 0, 0]), "floor": node(planes=[{"bone": "ROOT", "point": [0, .7, 0], "normal": [0, 2, 0]}], radius=.1),
             "limit": node(limit_angle=10), "ball": node(spheres=[{"bone": "A1", "center": [0, 0, 0], "radius": .3, "inner": True}], radius=0), "only": node(exclude=["A3"]), "other": node(root="B")}
    put("Characters/s/Forms/304_x/sz_physics.json", json.dumps({"nodes": list(nodes.values())}).encode())
    put("Characters/s/Forms/304_x/tail_physics.json", b"{}")
    put("Characters/s/Forms/305_x/sz_physics.json", json.dumps({"nodes": {"a": node(root="TAIL1", tail=True, wind={})}}).encode())
    put("Characters/s/Forms/305_x/tail_physics.json", b'{"kind": "Oozaru"}')
    lines = run()
    swings = [line.split(": ")[1] for line in lines[lines.index("sz_physics.json of 304") + 1:][:len(nodes)]]
    assert dict(zip(nodes, swings)) == {"hangs": "-0.80 0.96 0.02 0.00 0.20 0.00", "stiff": "0.00 1.00 0.80 0.00 1.00 0.80", "follows": "0.00 1.00 0.80 0.00 1.00 0.80", "floor": "-0.80 0.96 0.02 -0.59 0.80 0.06",
                                        "limit": "-0.14 0.99 0.79 0.00 0.86 0.79", "ball": "-0.23 0.99 -0.20 -0.17 0.76 -0.07", "only": "-0.20 0.99 0.60 -0.00 0.80 0.60", "other": "no bones"}, swings
    assert [line for line in lines if line.startswith("swing TAIL1")] == ["swing TAIL1: " + end for end in ("-0.80 0.96 0.02 0.00 0.20 0.00", "-0.01 1.00 0.80 0.00 1.00 0.80", "-0.02 1.00 0.80 -0.00 1.00 0.80")], lines
    # A tail of sz_physics.json is taken instead of the other file's.
    assert [line for line in lines if line.startswith(("234 has", "304 has", "305 has"))] == ["234 has TAIL1"] + ["304 has A1"] * 7 + ["304 has B", "304 has TAIL1", "305 has TAIL1"], lines
    # What holds for a whole file, and the wind: bones get wider from the third on, the end of a tail goes there and back, and faster with a charge.
    still = lambda **more: node(**{"root": "TAIL1", "tail": True, "damping": 1, "gravity": [0, 0, 0], "world_damping_location": 1, "stiffness": .5, **more})
    blows = lambda key=0, length=100, samples=(1, 1): {"key": key, "length": length, "samples": list(samples)}
    for form, file in {310: {"nodes": [node(root="A1", planes=nodes["floor"]["planes"], radius=.1)], "margin": .1, "margin_caps": {"A5": .05}},
                       311: {"nodes": [node(root="A1", planes=nodes["floor"]["planes"], radius=.1)], "radii": {"A5": .3}},
                       312: {"nodes": [still(wind={"speed": 2, "curves": [blows()]}), still(wind={"speed": 1, "charge_speed": 3, "scale": 2, "curves": [blows(2), blows(0, 5)]}),
                                         still(wind={"speed": 2, "snake": True, "curves": [blows(length=1000, samples=(0, 1))]}), still(root="A1", tail=False, wind={"speed": 2, "curves": [blows()]})]},
                       313: {"nodes": [node(damping=.2, radius=0, capsules=[{"bone": "A1", "a": [-1, -.5, 0], "b": [1, -.5, 0], "radius": .05}])], "segments": True}}.items():
        put(f"Characters/r/Forms/{form}_x/sz_physics.json", json.dumps(file).encode())
    # A skirt that a leg goes through, with less and more of what keeps it outside; and a tail behind that goes with the body.
    leg = [{"bone": "THIGH_L", "a": [0, -.05, 0], "b": [0, -.2, 0], "radius": .1}]
    skirt = lambda **more: [node(**{"root": f"SKT_{side}_01_1", "stiffness": .05, "gravity": [0, -10, 0], "radius": .02, "capsules": leg, **more}) for side in ("FR", "LT", "BK", "RT")]
    tails = lambda place: [still(world_damping_location=place, stiffness=0)]
    for form, file in {610: {"nodes": skirt() + tails(1)}, 611: {"nodes": skirt() + tails(0), "whole_thighs": True, "skirt_passes": 2}, 612: {"nodes": skirt(), "ring_stretch": 1.05},
                       613: {"nodes": skirt(), "whole_thighs": True, "skirt_passes": 2, "ring_stretch": 1.05}, 614: {"nodes": skirt(limit_angle=8), "whole_thighs": True},
                       615: {"nodes": skirt(limit_angle=8), "whole_thighs": True, "back_angle_after": True}, 616: {"nodes": skirt(), "whole_thighs": True}}.items():
        put(f"Characters/r/Forms/{form}_x/sz_physics.json", json.dumps(file).encode())
    # The steps of a rig, on the same body, whose left leg ends 89 degrees up behind it: the tail turns half as far, once by angles in degrees and once by
    # parts of turns, and its second bone rests farther out; then it goes to the leg, 20 centimetres beside it; and steps that name what is not there do nothing.
    game, half = [-.01, 0, 0, 0, 0, 0, .01, 0, 0, .01, 0, 0, 0, 0, 0, 1], math.radians(44.5)
    rig = lambda memory, *ops, **offset: {"name": "x", "bones": [{"name": name, "parent": parent, "local": [0, 0, 0, 1, 0, 0, -.4, 1, 1, 1], **offset} for name, parent in (("HIPS", -1), ("THIGH_L", 0), ("TAIL1", 0), ("TAIL2", 2))],
                                             "controls": [{"global": [0, 0, 0, 1, 0, 0, 0, 1, 1, 1]}], "memory": memory + [0] * (80 - len(memory)), "ops": [list(op) for op in ops]}
    for form, one in {620: rig([1, -90, 90, -45, 45], (1, 1, 0, 0, 10), (3, 0, 10, 20), (3, 8, 22, 1, 2, 3, 4, 0, 22), (1, 2, 0, 0, 30), (3, 1, 20, 30), (2, 2, 0, 30, 0)),
                      621: rig([1, 1, 0, 0, 0, math.pi / 3], (1, 1, 0, 0, 10), (3, 2, 10, 1, 50, 54), (3, 4, 54, 64), (3, 3, 54, 64, 64), (3, 3, 54, 64, 54), (2, -1, 0, 54, 0), (1, -1, 0, 0, 64),
                               (0, 30, 64, 4), (3, 12, 5, 5), (2, 2, 0, 30, 5, 1), (4, 3)),
                      622: rig([1, 20], (1, 1, 1, 0, 10), (3, 7, 14, 1, 14), (2, 2, 1, 10, 0), o=game),
                      623: rig([1], (), (1,), (9,), (4, -1), (1, 1e9, 0, 0, 0), (1, 1, 0, 0, 75), (2, -1e9, 1, 0, 0), (2, 2, 0, 1e8, 0), (0, 1e9, 0, 1e9), (0, 0, 1e9, 5), (3, 99, 1, 2, 3), (3, 8), (3, 3, -1, -1, -1), (3, 0, 79, 79))}.items():
        put(f"Characters/r/Forms/{form}_x/sz_physics.json", json.dumps({"nodes": [], "rigs": [one]}).encode())
    lines = run()
    told = {line.split(" of ")[1]: [] for line in lines if line.startswith("sz_physics.json of ")}
    for line in lines:
        if line.startswith("sz_physics.json of "): of = told[line.split(" of ")[1]]
        elif line.startswith(("swing ", "dance: ")): of.append(line.split(": ")[1])
    assert told["310"] == ["-0.80 0.96 0.02 -0.56 0.85 0.04"] and told["311"] == ["-0.80 0.99 0.02 -0.40 1.00 -0.02"] and told["313"] == ["-0.80 0.96 -0.00 0.00 0.22 0.10"], told
    assert told["312"] == ["0.08 1.00 0.80 0.08 1.00 0.80", "0.08 1.00 0.80 0.23 1.00 0.77", "-0.05 1.00 0.80 -0.06 1.00 0.80", "0.00 1.00 0.80 0.00 1.00 0.80"], told
    dances = [tuple(float(number) for number in told[str(form)][0].split() if number[-1].isdigit()) for form in range(610, 617)]
    legs, apart, tail, off = zip(*((d[:2], d[2], d[3:6], d[6:]) for d in dances))
    assert legs == ((.1, .1), (.12, .12), (.1, .1), (.12, .12), (.119, .119), (.119, .114), (.119, .119)), dances
    # Neighbours are 0.36 apart at rest. The skirt goes back to the pose in twelve steps; a tail that is not held by the place in the world goes with the body.
    assert apart[2] == apart[3] == .379 and min(apart[:2]) > .38 and tail[0] == (.2, 1, -.6) and tail[1][0] < .01 and all(before > .04 and after == 0 for before, after in off), dances
    tails = [[float(number) for number in told[str(form)][0].split()[6:9]] for form in range(620, 624)]
    up, out = math.sin(half), math.cos(half)
    for tail, expected in zip(tails, ((.2, 1 + .4 * up, -.2 - .4 * out), (.2, 1 + .6 * up, -.2 - .6 * out), (.1, 1 + .4 * math.sin(2 * half), -.4 * math.cos(2 * half)), (.2, 1, -.6))):
        assert all(abs(a - b) < .002 for a, b in zip(tail, expected)), tails
    wrong = {b'{"rigs": [{"bones": [{"name": "A1", "o": [1, 2, 3]}]}]}': "o has not as many numbers as it should have", b'{"rigs": [{"bones": [{"name": "A1", "parent": 1}]}]}': "a rig has no bone 1",
             b'{"rigs": [{"memory": [1e30]}]}': "a number is too large", b'{"rigs": [{"ops": [5]}]}': "",
             b'{"nodes": 5}': "", b"[]": "", b'{"nodes": []}': "it has no nodes", b'{"nodes": [{}]}': "", b'{"nodes": [{"root": "A1", "damping": 1e30}]}': "a number is too large",
             b'{"nodes": [{"root": "A1", "gravity": [1, 2]}]}': "gravity is not three numbers", b'{"nodes": [{"root": "A1", "curves": {"radius": 7}, "spheres": [{}]}]}': ""}
    for i, data in enumerate(wrong): put(f"Characters/v{i}/Forms/306_x/sz_physics.json", data)
    lines = run()
    for i, error in enumerate(wrong.values()): assert any(line.startswith(f"model_file_ignored v{i}/Forms/306_x/sz_physics.json: {error}") for line in lines), (i, lines)
    whole = json.dumps({"nodes": [node(tail=True, strength=.5, dummy_bone_length=.1, depth_rate=True, curves={"damping": [1, .5], "limit_angle": [0, 1, 2]}, limit_angle=20, capsules=[{"bone": "A1", "a": [0, 0, 0], "b": [0, 1, 0], "radius": .1}],
                                       **{k: v for k, v in nodes[name].items() if k in ("planes", "spheres")}) for name in ("floor", "ball")]}).encode()

    # Shapes of a face: what shows at once and in the end, with other eyes, mouths and bones.
    for name, data in {"400_1p": shapes(), "400": shapes(1), "401_1p": BY_LIPS, "401_2p": shapes(3, rules=((3, 0, 2, 0, 0, 1, 1),), lips=b"LIPS" + struct.pack("<I4f", 2, .1, .2, -.1, .4)), "404_1p": IN_INTRO, "402_D_1p": shapes(2, rules=((0, 1, 1, 1, 0, .2, .2), (1, 2, 0, 1, 2, 20, 20)))}.items(): put(f"Characters/f/chara_{name}.szface", data)
    for i, data in enumerate(WRONG_SHAPES.values()): put(f"Characters/g/{i}/chara_403_1p.szface", data)
    lines = run("400_1p", "400_2p", "402_1p", "402_D_1p")
    assert [line for line in lines if " has " in line and line[0] == "4"] == ["400_1p has chara_400_1p.szface", "400_2p has chara_400.szface", "402_D_1p has chara_402_D_1p.szface"], lines
    seen = {}
    for line in lines:
        if line.startswith("shapes of "): of = seen.setdefault(line[16:-7], [])
        elif line.startswith(("shapes ", "look ", "eyes ", "track ")): of.append(line.split(":")[-1].strip())
    # Eyes and mouth: none, second, too high; the jaw a quarter and all the way; the lid half and all the way. Expressions come at 30 % a step.
    assert seen["400"] == ["0 0 0 0 then 0 0 0 0"] * 3 + ["0 0 0 0.5 then 0 0 0 0.5", "0 0 0 1 then 0 0 0 1"] + ["0 0 0 0 then 0 0 0 0"] * 2, seen
    assert seen["400_1p"][:15] == ["0.3 0 0 0 then 1 0 0 0"] + ["0 0.3 0.225 0 then 0 1 0.75 0"] * 2 + ["0.3 0 0 0.5 then 1 0 0 0.5", "0.3 0 0 1 then 1 0 0 1", "0.15 0.5 0 0 then 0.5 0.5 0 0", "0 1 0 0 then 0 1 0 0"
                              ] + ["look 0.75 0.5"] * 3 + ["look 0.9 0.3"] + ["look 0.75 0.5"] * 3 + ["look 1 0.5"], seen
    end = lambda name, case: seen[name][case].split(" then ")[1]
    assert [end("401_1p", case) for case in (0, 3, 4)] == ["1 0 0.375 0.375", "1 0 0.562 0.5", "1 0 0.375 1"] and [end("401_2p", case) for case in (0, 1)] == ["1 0 0 0.5", "0 1 0.75 0.25"], seen
    assert seen["402_D_1p"][3:6] == ["0 0.5 0 0 then 0 0.5 0 0", "0 1 0 0 then 0 1 0 0", "0 0 0 0 then 0 0 0 0"], seen
    # Eyes that follow (the look at once, then in the end) and tracks: two frames with eyes of their own, and one frame that only has a shape.
    assert seen["404_1p"][15:] == ["1 1 0 0 0 0 1 1 0 0 0 0", "1 1 0.01 0 0.02 0 1 1 0.05 0 0.1 0", "1 1 0 0.02 0 -0.04 1 1 0 0.1 0 -0.2", "1 1 0.02 0 0.04 0 1 1 0.1 0 0.2 0"] + ["1 1 0 0 0 0 1 1 0 0 0 0"] * 2 + [
        "1 1 0 -0.5 0 1 1 1 0 -0.5 0 1", "0.25 0 0 0.5 1 1 0.1 0.2 0.3 0.4"] + ["0 0 0 1 2 1 0 0 0 0"] * 2 + ["0.3 0 1 0 1 1 0 0 0 0"] * 3, seen
    for i, error in enumerate(WRONG_SHAPES): assert f"model_file_ignored g/{i}/chara_403_1p.szface: {error}" in lines, (error, lines)

    # What a player took from Raging Blast 1 lies beside the folder Modloader, as for the original port.
    put("game/content/rb1/characters/r/chara_001_1p.xv2face", FACE)
    first = lambda: [line for line in subprocess.run([sys.argv[1], root / "game" / "Modloader"], capture_output=True, encoding="utf-8", check=True).stdout.splitlines() if line != "234 has TAIL1"]
    assert first()[:2] == ["shaders: 0 bytes", "face chara_001_1p.xv2face"], first()[:2]
    shaders = struct.pack(">9I", 0x53505233, 65537, 2, 0, 0, 1, 2, 3, 4) + bytes(28 + 10)
    head = lambda name, data: struct.pack(">4s4I", b"STPK", 1, 1, 16, 0)[:16] + struct.pack(">4I32s", 64, len(data), 0, 0, name) + data
    for at, data in (("content/rb1/shaders/000022__", shaders), ("Modloader/Shaders/RB1/", shaders + b"longer")):
        put(f"game/{at}db_font_pad_PS3_s.zpak", head(b"db_character_shader_x360.spr", data))
        assert first()[0] == f"shaders: {len(data)} bytes", first()[0]
        put(f"game/{at}db_font_pad_PS3_s.zpak", head(b"db_character_shader_x360.spr", data[:70]))
        assert first()[0].endswith("db_font_pad_PS3_s.zpak has no shaders of characters"), first()[0]
        (root / f"game/{at}db_font_pad_PS3_s.zpak").unlink()

    # Damaged files: each is used or refused with a message, and none stops the program.
    chance = random.Random(4)
    for i in range(500):
        data = bytearray(FACE[:chance.randrange(len(FACE) + 1)] if i % 5 == 0 else FACE)
        for _ in range(chance.randrange(1, 4) if data else 0):
            at = chance.randrange(len(data))
            if chance.random() < .5: data[at] = chance.randrange(256)
            else: data[at:at + 4] = struct.pack("<I", chance.choice((0, 1, 0xFFFF, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFF)))
        put(f"Characters/z/{i}/chara_304_1p.xv2face", bytes(data))
    lines = run()
    assert sum(line.startswith(("face ", "model_file_ignored z")) for line in lines) == 500 + 4 + 0, len(lines)
    for i in range(500):
        good = (IN_INTRO, BY_LIPS, shapes(chance.randrange(1, 5)))[i % 3]
        data = bytearray(good[:chance.randrange(len(good))] if i % 5 == 0 else good)
        for _ in range(chance.randrange(1, 4) if data else 0):
            at = chance.randrange(len(data))
            if chance.random() < .5: data[at] = chance.randrange(256)
            else: data[at:at + 4] = struct.pack("<I", chance.choice((0, 1, 0xFFFF, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFF, 0x7F000000)))
        put(f"Characters/x/{i}/chara_405_1p.szface", bytes(data))
    lines = run()
    used, refused = lines.count("shapes of chara_405_1p.szface"), sum(line.startswith("model_file_ignored x/") for line in lines)
    assert used + refused == 500 and min(used, refused) > 50 and not any("999" in line.split() for line in lines if line.startswith("shapes ")), (used, refused)
    for i in range(500):
        data = bytearray(whole)
        for _ in range(chance.randrange(1, 4)):
            at = chance.choice([i for i, c in enumerate(data) if i % 3 == 0 or chr(c).isdigit()])
            data[at:at + 1] = chance.choice((b"", b"0", b"-9", b"999", b"1e30", b"-1e-30", b"null", b'"', b"[", bytes([chance.randrange(256)])))
        put(f"Characters/y/{i}/Forms/307_x/sz_physics.json", bytes(data))
    lines = run()
    used, refused = lines.count("sz_physics.json of 307"), sum(line.startswith("model_file_ignored y/") for line in lines)
    assert used + refused == 500 and min(used, refused) > 50 and not any("STRETCHED" in line for line in lines), (used, refused, [line for line in lines if "STRETCHED" in line])
print("all as expected")
