#!/usr/bin/env python3
"""check_models.py CHECK_MODELS: made-up files as the original port's converters write them. No real one was at hand."""
import pathlib, random, struct, subprocess, sys, tempfile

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
    unused = ["a/chara_304_1p.szface", "a/fur.utfur"]
    for name in unused: put(f"Characters/{name}")
    put("Characters/a/character.json", b"{}")
    lines = run("304_1p", "304_D_1p", "304_2p", "304_D_2p", "012_1p", "012_D_2p", "012_3p", "005_1p")
    looks = [line for line in lines if line.startswith(("eye", "mouth"))]
    rest, turned = "1 0 0 0 0 1 0 0 0 0 1 0 0 {} 0 1", "0 2 0 0 -1 0 0 0 0 0 1 0 1 2 {} 1"
    assert looks == [line for picture, part in (("-1", 0), ("0", 0), ("1", .5), ("2.5", 1), ("9", 1)) for line in (f"eye {picture} lid: " + rest.format(f"{-4 * part:g}"), f"eye {picture} jaw: " + turned.format(f"{5 - 2 * part:g}"))
                     ] + [f"mouth {picture} jaw: " + turned.format(5) for picture in ("-1", "0", "1", "2.5", "9")], looks
    chosen = [line for line in lines if line[0].isdigit()]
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

    # What a player took from Raging Blast 1 lies beside the folder Modloader, as for the original port.
    put("game/content/rb1/characters/r/chara_001_1p.xv2face", FACE)
    first = lambda: subprocess.run([sys.argv[1], root / "game" / "Modloader"], capture_output=True, encoding="utf-8", check=True).stdout.splitlines()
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
print("all as expected")
