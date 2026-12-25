#!/usr/bin/env python3
"""check_xv2_models.py CHECK_MODELS: a made-up .xv2char, as the original port's reader wants it, on a made-up model of the game. No real one was at hand."""
import pathlib, random, struct, subprocess, sys, tempfile

from made_model import Read, at, dds, le, name64, pack, row, structure


def xv2(bones, meshes, materials, pictures, programs=1):
    """bones: (parent, bone of the game, where that is); meshes: (name, material, bones, [(place, normal, uv, bones, weights)], indices); materials: (name, numbers, picture)"""
    vertices, indices, parts, submeshes, count = b"", [], b"", b"", 0
    for name, material, palette, list_, order in meshes:
        submeshes += le(len(indices), len(order), len(palette)) + struct.pack("<24H", *palette, *[0] * (24 - len(palette)))
        parts += name64(name) + le(material, 0, 0, len(parts) // 84, 1)
        indices += [i + count for i in order]
        for place, normal, uv, held, weights in list_: vertices += struct.pack("<8f", *place, *normal, *uv) + bytes(8) + b"\xff" * 4 + bytes(held) + struct.pack("<3f", *weights)
        count += len(list_)
    return (b"XV2H" + le(1, len(bones), count, len(indices), len(meshes), len(meshes), len(materials), programs, len(pictures))
            + b"".join(name64(f"b{i}") + struct.pack("<ii32f", parent, node, *at(9, 9, 9), *where) for i, (parent, node, where) in enumerate(bones)) + vertices + le(*indices) + parts + submeshes
            + b"".join(name64(name) + name64("TOON") + struct.pack("<iii", 0, 0, palette) + le(len(numbers)) + b"".join(name64(n) + struct.pack("<f", v) for n, v in numbers) + le(1)
                       + struct.pack("<iBBHff", picture, 0, 0, 0, 2, 1) for name, numbers, picture, palette in materials)
            + (le(5) + b"DXBC!" + le(1) + name64("cb") + le(0, 16, 1) + name64("MatCol0") + le(0, 16) + le(1) + name64("sampler") + le(0, 1)) * programs + b"".join(le(len(p)) + p for p in pictures))


REST = [at(0, 0, 0), at(0, 5, 0)]
BONES = [(-1, 0, at(0, 0, 0)), (0, 1, at(1, 0, 0)), (1, -1, at(7, 7, 7)), (-1, -1, at(3, 3, 3)), (0, 1, (0,) * 16)]  # the game's bone 1; one below it; one without any; one that cannot be used
up = (0, 0, 1)
SHEET = [((x, y, 0), up, (x, y), (1, 0, 0, 0), (1, 0, 0)) for y in range(3) for x in range(3)]
ORDER = [i for y in range(2) for x in range(2) for i in (y * 3 + x, y * 3 + x + 1, y * 3 + x + 3, y * 3 + x + 1, y * 3 + x + 4, y * 3 + x + 3)]
MESHES = [("sheet", 0, [0, 1], SHEET, ORDER), ("mixed", 1, [0, 2, 3, 4], [((1, 0, 0), up, (0, 0), (0, 1, 0, 0), (.5, .5, 0)), ((2, 0, 0), up, (1, 0), (2, 0, 0, 0), (1, 0, 0)), ((2, 1, 0), up, (0, 1), (3, 0, 0, 1), (1, 0, 0))], [0, 1, 2]),
          ("hull", 2, [0], SHEET[:3], [0, 1, 2])]
MATERIALS = [("skin", [("MatDifR", 1), ("BackFace", 1)], 0, -1), ("cloth", [], 1, 0), ("body_OutLine", [], 0, -1)]
BLOCKS = bytes(i // 8 % 251 for i in range(64 * 64 * 8))
PICTURES = [dds(b"DXT1", 256, 256, BLOCKS), dds(b"ATI2", 64, 64, bytes(4096))]
FILE = xv2(BONES, MESHES, MATERIALS, PICTURES)
CARRIER = [structure(REST), bytes(range(256)) + bytes(32), b"\x11" * 0x1000 + bytes(0x6000)]

with tempfile.TemporaryDirectory() as temp:
    root = pathlib.Path(temp)
    def convert(data, carrier=CARRIER):
        files = [root / n for n in ("a.xv2char", "a.spr", "a.ioram", "a.vram")]
        for file, content in zip(files, (data, *carrier)): file.write_bytes(content)
        done = subprocess.run([sys.argv[1], "convert", *files], capture_output=True, encoding="utf-8", errors="replace")
        assert done.returncode in (0, 1) and not done.stderr, (done.returncode, done.stderr[-2000:])
        return done.returncode == 0, done.stdout.splitlines(), [file.read_bytes() for file in files[1:]]

    good, lost, files = convert(FILE)
    assert good and lost == ["1 of its 2 materials have no picture that this port can show, they are grey", "1 of its 2 materials take colours from a palette, which only the file's own shaders can do"], lost
    model = Read(*files)
    assert model.words("VBUF", "bodyShape:SKIN")[4] == 3 and not any(any(p) for p, *_ in model.corners("bodyShape:SKIN"))  # still there, with nothing to see
    sheet, mixed = model.corners("xv2_0Shape:xv2_0"), model.corners("xv2_1Shape:xv2_1")
    moved = row((0, 0, 0), at(-1, 5, 0))  # from the bone's place in the file to its place in the game
    triangles = set()
    for i in range(len(sheet) - 2):
        a, b, c = [corner[0] for corner in (sheet[i:i + 3] if i % 2 == 0 else (sheet[i + 1], sheet[i], sheet[i + 2]))]
        if len({a, b, c}) < 3: continue
        assert (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]) > 0  # the front is where the normals point
        triangles.add(frozenset((a, b, c)))
    assert triangles == {frozenset(tuple(v + m for v, m in zip(SHEET[i][0], moved)) for i in ORDER[t:t + 3]) for t in range(0, len(ORDER), 3)}, triangles
    assert len(sheet) < len(ORDER) and all(held == [(1, 1)] and n == up and uv == ((p[0] + 1) * 2, p[1] - 5) for p, n, held, uv in sheet)
    corners = {uv: (p, sorted(held)) for p, _, held, uv in mixed}
    assert corners[0, 0] == ((.5, 2.5, 0), [(.5, 0), (.5, 1)]) and corners[2, 0] == ((2, 0, 0), [(1, 0)]) and corners[0, 1] == ((2, 1, 0), [(1, 0)]), corners  # half each; without a bone; without a place
    assert ("MTRL", "xv2_0_twosided") in model.things and ("MTRL", "xv2_1") in model.things and not any("xv2_2" in thing for _, thing in model.things)
    look = lambda material: {model.text(use): model.text(picture) for use, picture in zip(*[iter(model.words("MTRL", material)[28:])] * 2) if use}
    assert look("xv2_0_twosided") == {"COLORMAP": "xv2_picture_0", "TOONMAP": "ramp"} and look("xv2_1") == {"COLORMAP": "xv2_grey", "TOONMAP": "ramp"}
    picture, ramp, old = (model.words("TX2D", name) for name in ("xv2_picture_0", "ramp", "skin"))
    swapped = b"".join(BLOCKS[i:i + 2][::-1] for i in range(0, len(BLOCKS), 2))
    kept = files[2][picture[1]:picture[1] + 0x8000]
    assert picture[4] == 0x1000100 and sorted(kept[i:i + 8] for i in range(0, 0x8000, 8)) == sorted(swapped[i:i + 8] for i in range(0, 0x8000, 8)) and old == ramp and files[2][ramp[1]:ramp[1] + 0x1000] == b"\x11" * 0x1000
    scene = model.rows(model.things["SCNE", "scene"][6], 1)[0]
    nodes = {model.text(n): (model.u(model.data + place, 5), kids, rows) for n, place, _, kids, rows in model.rows(scene[4], scene[3])}
    assert list(nodes) == ["|model|xv2_0:xv2_0", "|model|xv2_0", "|model|xv2_1:xv2_1", "|model|xv2_1", "|model"], list(nodes)
    assert [model.text(w) for w in nodes["|model|xv2_0:xv2_0"][0][1:]] == ["mesh", "xv2_0Shape:xv2_0", "", "|model|xv2_0"] and [model.text(w) for w in nodes["|model|xv2_0"][0][1:]] == ["shape", "xv2_0Shape", "", "|model"]

    # Turned round, it is turned back.
    back = Read(*convert(xv2(BONES, [(*MESHES[0][:4], ORDER[::-1])], MATERIALS, PICTURES))[2]).corners("xv2_0Shape:xv2_0")
    assert (back[1][0][0] - back[0][0][0]) * (back[2][0][1] - back[0][0][1]) - (back[1][0][1] - back[0][0][1]) * (back[2][0][0] - back[0][0][0]) > 0

    # More triangles than the console can draw at once are more meshes with the same material.
    many = Read(*convert(xv2(BONES, [("a", 0, [0], SHEET * 3700, list(range(33300)))], MATERIALS, PICTURES))[2])
    assert all(("VBUF", f"{n}Shape:{n}") in many.things and many.words("VBUF", f"{n}Shape:{n}")[4] <= 65535 for n in ("xv2_0", "xv2_0_1")) and [n for kind, n in many.things if kind == "MTRL"] == ["SKIN", "xv2_0_twosided"]

    for wrong, error in ((b"XV2X" + FILE[4:], "it is not an .xv2char"), (b"XV2H" + le(2) + FILE[8:], "it has version 2, not 1"), (FILE[:-1], "it ends too early"), (xv2(BONES, MESHES[2:], MATERIALS, PICTURES), "there is nothing in it that can be shown"),
                         (xv2(BONES, [("a", 0, [0], SHEET[:3], [0, 1, 9])], MATERIALS, []), "it needs a vertex that is not there"), (xv2(BONES, [("a", 7, [0], SHEET, ORDER)], MATERIALS, []), "a part of it needs something that is not there"),
                         (xv2(BONES, [("a", 0, [9], SHEET, ORDER)], MATERIALS, []), "a mesh of it needs a bone that is not there"),
                         (xv2(BONES, [("a", 0, [0], [((float("inf"), 0, 0), *SHEET[0][1:])] * 3, [0, 1, 2])], MATERIALS, []), "a vertex of it has a number that is none")):
        assert convert(wrong)[:2] == (False, [error]), (error, convert(wrong)[:2])
    assert convert(FILE, [b"SPR3", *CARRIER[1:]])[1] == ["the model that it goes with cannot be read"]

    # Beside the files of the game: whole and torn clothes, and once made it is not made again.
    def put(name, data):
        (root / "M" / name).parent.mkdir(parents=True, exist_ok=True)
        (root / "M" / name).write_bytes(data)
    for number, (name, data) in enumerate(((b"a.ioram", CARRIER[1]), (b"a.spr", CARRIER[0]), (b"a.vram", CARRIER[2]))): put(f"game/{number}", pack(name, data))
    put("Characters/x/chara_012_1p.xv2char", FILE), put("Characters/x/chara_013_1p.xv2char", FILE)
    run = lambda: subprocess.run([sys.argv[1], root / "M"], capture_output=True, encoding="utf-8", check=True).stdout.splitlines()
    lines = run()
    assert [line for line in lines if line.startswith("game's")] == [f"game's 012_x_0_1p_{c}.zpak: model_{c}.pak" for c in "isv"], lines
    assert "model_file_ignored chara_013_1p.xv2char: there is no model that it goes with" in lines and any(line.startswith("xv2_model_used chara_012_1p.xv2char: is costume 1 of 12, drawn like the game's own; 1 of its 2") for line in lines), lines
    made = next((root / "M/Cache/Xv2Models").glob("*/model_s.pak"))
    assert files[0] in made.read_bytes() and (before := made.stat().st_mtime_ns) and run() == lines and made.stat().st_mtime_ns == before
    put("Characters/x/chara_012_1p.xv2char", xv2(BONES, MESHES[:1], MATERIALS, PICTURES[:1]))
    assert any(line.endswith("drawn like the game's own") for line in run()) and made.stat().st_mtime_ns != before

    # A mod with a normal model takes the file that lies in its own folder.
    put("Characters/304_new_0/character.json", b'{"schema_version": 2, "id": 304, "name": "N", "extends": "rb2:characters/001", "forms": [{"id": 0, "name": "F", "model": "local:model"}]}')
    for c, name, data in (("i", b"a.ioram", CARRIER[1]), ("s", b"a.spr", CARRIER[0]), ("v", b"a.vram", CARRIER[2])):
        for torn in ("", "d_"): put(f"Characters/304_new_0/model/304_new_{torn}1p_{c}.pak", pack(name, data))
    of_mod = lambda: sorted(line for line in run() if line.startswith("mod's"))
    assert of_mod() == sorted(f"mod's 304{torn}: 304_new_{d}1p_{c}.pak" for torn, d in (("", ""), (" torn", "d_")) for c in "isv"), run()
    put("Characters/304_new_0/model/chara_304_d_1p.xv2char", FILE)
    assert of_mod() == sorted([f"mod's 304: 304_new_1p_{c}.pak" for c in "isv"] + [f"mod's 304 torn: model_{c}.pak" for c in "isv"]), run()
    put("Characters/304_new_0/chara_304_1p.xv2char", FILE), put("Characters/304_new_0/model/chara_304_d_1p.xv2char", FILE[:-1])
    assert of_mod() == sorted([f"mod's 304: model_{c}.pak" for c in "isv"] + [f"mod's 304 torn: 304_new_d_1p_{c}.pak" for c in "isv"]) and "model_file_ignored chara_304_d_1p.xv2char: it ends too early" in run(), run()

    # Damaged files: each is used or refused with a message, and none stops the program.
    chance = random.Random(4)
    def damage(data):
        data = bytearray(data[:chance.randrange(len(data) + 1)] if chance.random() < .15 else data)
        for _ in range(chance.randrange(1, 4) if data else 0):
            place = chance.randrange(min(len(data), 6000))  # behind that is only the picture
            if chance.random() < .5: data[place] = chance.randrange(256)
            else: data[place:place + 4] = le(chance.choice((0, 1, 0xFFFF, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFF)))
        return bytes(data)
    results = [convert(damage(FILE))[:2] for _ in range(400)] + [convert(FILE, [damage(CARRIER[0]), *CARRIER[1:]])[:2] for _ in range(400)]
    assert all(good or len(lines) == 1 for good, lines in results) and 100 < sum(good for good, _ in results) < 700, sum(good for good, _ in results)
print("all as expected")
