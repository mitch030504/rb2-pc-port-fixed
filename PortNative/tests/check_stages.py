#!/usr/bin/env python3
"""check_stages.py CHECK_STAGES: converts made-up stages of the PS3 version with made-up files of the disc, and looks where everything went."""
import os, pathlib, struct, subprocess, sys, tempfile, zlib
from ps3_cases import blocks, entries_of, numbers, pack, parts_of, place, structure, texture, texture_size, turned, u32


SKY, LONG, BIG, NORMAL = numbers(256, 4), numbers(texture_size(1024, 128, 8, 4) // 8, 8), numbers(128 * 128, 4), (bytes([1, 2, 3, 4, 5, 6, 7, 8]) + b"\xe0\x07\0\0" + bytes(4)) * 1024
TEXTURES, vram = [], b""
for text, data, *look in (("sky", SKY, 16, 16, 1, 0), ("long", LONG, 1024, 128, 4, 8), ("big", BIG, 128, 128, 1, 0), ("normal", NORMAL, 128, 128, 1, 32)):
    TEXTURES.append(("TX2D", text, texture(len(vram), len(data), *look), b""))
    vram += data
ioram = bytes(range(240))
# Position, colour and normal in rows of 20 bytes, and the colours behind them in a stream of their own; the second list has the same vertices.
VERTICES = [("VBUF", text, bytes(8) + u32(0, 160, 8, 0x60000) + struct.pack(">HH", 4, 4), [(6, 20, 0), (7, 20, 12), (14, 20, 16), (7, 4, 160)]) for text in ("land", "land2")]
SHADERS = [("VSHD", "plain", bytes(8), b"P" * 40), ("PSHD", "plain", b"", b"Q" * 40), ("PSHD", "Rare", b"", b"R" * 40)]
xbox = lambda *shaders: structure(b"SPR3", [*shaders, ("SCNE", "x", b"", b"")], room=0)
DISC = {"map_03": {"map_03.dat": b"own light", "map_03.spr": xbox(("VSHD", "plain", b"\0" * 7 + b"v", b"p" * 17), ("PSHD", "plain", b"", b"q" * 16)),
                   "map_03_scatter.spr": xbox(("VSHD", "plain", b"\0" * 7 + b"s", b"scatter")), "map_03_sink.spr": xbox()},
        "map_03_i": {"map_03.ioram": b"other", "map_03_sink.ioram": b"sink"}, "map_03_v": {"map_03.vram": b"other", "map_03_scatter.vram": b"", "map_03_sink.vram": b"sink pixels"}}
for number in range(15):
    if number != 3: DISC[f"map_{number:02}"] = {"other.spr": xbox(("PSHD", "rare", b"", b"r%02d" % number)) if number > 6 else xbox()}
SCENE = {"MAP_03.spr": structure(b"SPRP", TEXTURES + SHADERS + VERTICES), "map_03_scatter.spr": structure(b"SPRP", TEXTURES[:1] + SHADERS[:1]), "map_03.dat": b"mod's light"}
STAGE = [SCENE, {"map_03.ioram": ioram}, {"map_03_scatter.vram": SKY, "map_03.vram": vram}]
changed = lambda file, **parts: [{**{k: v for k, v in s.items() if k not in parts.get("without", ())}, **(parts["add"] if i == file else {})} for i, s in enumerate(STAGE)]
spr = lambda *entries: {"MAP_03.spr": structure(b"SPRP", list(entries))}
MODS = {
    ("Maps", "good", "converted"): STAGE, ("Cache/Rb2Mods/x/Maps", "good", "paired"): STAGE,
    ("Maps", "child", "native"): changed(0, add={"map_03_boat.spr": b"x"}),
    ("Maps", "shader", "native"): changed(0, add=spr(("PSHD", "Nowhere", b"", b"N" * 40))),
    ("Maps", "small", "native"): changed(0, add={"MAP_03.spr": structure(b"SPRP", [("VSHD", "plain", bytes(8), b"P")], room=0)}),
    ("Maps", "vertices", "native"): changed(1, add={"map_03.ioram": ioram[:-49]}),
    ("Maps", "no ioram", "native"): changed(0, add={}, without=["map_03.ioram"]),
    ("Maps", "no vram", "native"): changed(0, add={}, without=["map_03.vram"]),
    ("Maps", "broken", "native"): changed(0, add={"MAP_03.spr": SCENE["MAP_03.spr"][:0x90]}),
}
ERRORS = {"child": "the game's stage has no map_03_boat.spr", "shader": "the game has no shader Nowhere", "small": "the game's shader plain does not fit in the place of the PS3's", "vertices": "the vertices of land are outside the IORAM",
          "no ioram": "MAP_03.spr has no MAP_03.ioram", "no vram": "MAP_03.spr has no MAP_03.vram", "broken": "invalid SPR layout"}

with tempfile.TemporaryDirectory() as temp:
    root, disc = pathlib.Path(temp, "Modloader"), pathlib.Path(temp, "disc")
    disc.mkdir()
    for name, parts in DISC.items(): (disc / f"{name}.zpak").write_bytes(pack(list(parts.items())))
    for (maps, folder, mode), files in MODS.items():
        (root / maps / folder).mkdir(parents=True)
        for ending, parts in zip(("", "_i", "_v"), files): (root / maps / folder / f"map_03{ending}.zpak").write_bytes(pack(list(parts.items())))
        table = root / maps / "maps.tsv"
        if not table.exists(): table.write_text("base_stage_id\tdirectory\tdisplay_name\timport_mode\n")
        with table.open("a") as file: file.write(f"3\t{folder}\t{folder}\t{mode}\n")
    # A stage with pictures of its own for two textures: 256 x 128 of one colour with a clear left half, and a normal map. And its water.
    def png(width, height, row, bits=8, kind=6, colours=b""):
        part = lambda kind, data: struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
        return b"\x89PNG\r\n\x1a\n" + part(b"IHDR", struct.pack(">IIBBBBB", width, height, bits, kind, 0, 0, 0)) + part(b"PLTE", colours) + part(b"IDAT", zlib.compress((b"\0" + row) * height)) + part(b"IEND", b"")
    maps = root / "Cache/Rb2Mods/y/Maps"
    (maps / "painted/Textures").mkdir(parents=True)
    for ending, parts in zip(("", "_i", "_v"), STAGE): (maps / f"painted/map_03{ending}.zpak").write_bytes(pack(list(parts.items())))
    (maps / "maps.tsv").write_text("base_stage_id\tdirectory\tdisplay_name\timport_mode\n3\tpainted\tpainted\tconverted\n")
    (maps / "painted/Textures/long.png").write_bytes(png(256, 128, bytes([255, 0, 0, 0]) * 128 + bytes([255, 0, 0, 255]) * 128))
    (maps / "painted/Textures/normal__tx2d_3.png").write_bytes(png(128, 128, bytes([200, 100, 0, 255]) * 128))
    (maps / "painted/Textures/normal.png").write_bytes(b"not used")
    # "land" from the mod's own vertices; "land2" has another size there and stays.
    (maps / "painted/vertex_streams.bin").write_bytes(b"skipped!" + bytes(range(100, 200)) * 2)
    (maps / "painted/vertex_streams.tsv").write_text("vbuf_name\toffset\tsize\nland\t8\t160\nland2\t8\t96\nPCMAP_100_x\t0\t8\n")
    (maps / "painted/water_region.txt").write_text("center_x 1.5\ncenter_z -2\nradius 40\n")
    run = lambda *more: subprocess.run([sys.argv[1], str(root), *more], capture_output=True, text=True, check=True).stdout.splitlines()

    lines = run()
    assert lines[0] == "stage_ignored good: it cannot be converted from the PS3 game: the player's own disc is needed for it" and not any(" like " in line for line in lines), lines
    lines = run(str(disc))
    cache = root / "Cache/PS3Maps"
    assert lines[:2] == [f"good like 3: {cache}/{name}/map_03.zpak {cache}/{name}/map_03_i.zpak {cache}/{name}/map_03_v.zpak" for name in ("good", "x-good")], lines
    painted = root / "Cache/StageExtras/y-painted"
    assert lines[2:4] == [f"painted like 3: {painted}/map_03.zpak {painted}/map_03_i.zpak {painted}/map_03_v.zpak", "water 1.5 -2 40"], lines
    painted = [parts_of((painted / f"map_03{ending}.zpak").read_bytes()) for ending in ("", "_v", "_i")]
    assert sorted(lines[4:]) == sorted(f"stage_ignored {name}: it cannot be converted from the PS3 game: {error}" for name, error in ERRORS.items()), lines
    before = [os.stat(cache / "good" / name).st_mtime_ns for name in ("map_03.zpak", "map_03_v.zpak")]
    assert run() [:2] == lines[:2] and before == [os.stat(cache / "good" / name).st_mtime_ns for name in ("map_03.zpak", "map_03_v.zpak")], "it was converted twice"
    scene, indices, vertices = (parts_of((cache / "good" / f"map_03{ending}.zpak").read_bytes()) for ending in ("", "_i", "_v"))
    paired = parts_of((cache / "x-good/map_03.zpak").read_bytes())

# The parts of the disc, in its order.
assert list(scene) == list(DISC["map_03"]) and scene["map_03.dat"] == b"mod's light" and paired["map_03.dat"] == b"own light", list(scene)
assert scene["map_03_sink.spr"] == DISC["map_03"]["map_03_sink.spr"] and indices["map_03_sink.ioram"] == b"sink" and vertices["map_03_sink.vram"] == b"sink pixels"
# Colours: RGBA to ARGB, once.
want = bytearray(ioram)
for at in [*range(12, 160, 20), *range(160, 192, 4)]: want[at:at + 4] = want[at + 3:at + 4] + want[at:at + 3]
assert indices["map_03.ioram"] == want, "colours"
# Shaders: from the same part, the stage, or the first other stage that has it. The rest of the structure stays where it was.
def programs(part):
    data = scene[part]
    assert data[:4] == b"SPR3" and len(data) == len(SCENE["MAP_03.spr" if part == "map_03.spr" else part]), part
    for kind, text, description, base in entries_of(data):
        if kind not in ("VSHD", "PSHD"): continue
        _, start, again, size = struct.unpack_from(">IIII", description)
        assert start == again and start % 16 == 0
        yield kind, text, data[base + start:base + start + size], description[16:]
assert list(programs("map_03.spr")) == [("VSHD", "plain", b"p" * 17, b"\0" * 7 + b"v"), ("PSHD", "plain", b"q" * 16, b""), ("PSHD", "Rare", b"r07", b"")], list(programs("map_03.spr"))
assert list(programs("map_03_scatter.spr")) == [("VSHD", "plain", b"scatter", b"\0" * 7 + b"s")]
# Textures.
found, pixels = {text: struct.unpack_from(">IIIIHHHH", description) for kind, text, description, _ in entries_of(scene["map_03.spr"]) if kind == "TX2D"}, vertices["map_03.vram"]
def z_order(x, y): return sum((x >> bit & 1) << bit * 2 | (y >> bit & 1) << bit * 2 + 1 for bit in range(10))
flags, start = found["sky"][:2]  # rows of 256 bytes; the console looks 16 pixels to the right
assert flags == 0x80 and all(pixels[start + y * 256 + side + x * 4:][:4] == SKY[z_order(x, y) * 4:][:4] for x in range(16) for y in range(16) for side in (0, 64)), "sky"
flags, start = found["big"][:2]
assert flags == 0 and all(pixels[start + place(x, y, 128, 2):][:4] == BIG[z_order(x, y) * 4:][:4] for x in range(128) for y in range(128)), "big"
flags, start = found["normal"][:2]
assert flags == 0 and pixels[start:start + 16] == b"\xff\xff" + bytes(6) + turned(NORMAL[:8]), pixels[start:start + 16].hex()
start, mips = found["long"][1], found["long"][7]
assert mips == 4
got = [blocks(pixels, start + page * 32 * 8, 256 >> level, 32 >> level, top=4 * (level == 3)) for level, page in enumerate((0, 256, 384, 448))]  # the last, 128 x 16, lies 16 pixels down
assert b"".join(got) == turned(LONG), [turned(LONG).find(level) for level in got]
# Own vertices, behind the stage's.
data, own = painted[0]["map_03.spr"], painted[2]["map_03.ioram"]
places = {text: struct.unpack_from(">II", description, 8) for kind, text, description, _ in entries_of(data) if kind == "VBUF"}
assert own[:240] == want and places == {"land": (256, 160), "land2": (0, 160)} and own[256:] == (bytes(range(100, 200)) * 2)[:160] and struct.unpack_from(">I", data, 0x28) == (len(own),), places
# Own pictures: DXT5 of 256 x 128 in the place of the DXT1 texture, two channels for the normal map; the others keep their bytes.
assert painted[1]["map_03_scatter.vram"] == vertices["map_03_scatter.vram"]
other = {text: (struct.unpack_from(">IIIIHHHH", description), description[32]) for kind, text, description, _ in entries_of(painted[0]["map_03.spr"]) if kind == "TX2D"}
for text in ("sky", "big"):
    size = found[text][3]
    assert other[text][0][0] == found[text][0] and painted[1]["map_03.vram"][other[text][0][1]:][:size] == pixels[found[text][1]:][:size], text
(flags, start, _, _, *look), form = other["long"]
pixels = painted[1]["map_03.vram"]
at = lambda x: pixels[start + place(x, 0, 64, 4):][:16]
assert flags == 0x20 and look[:2] == [256, 128] and look[3] >= 3 and form == 24, other["long"]
assert at(0) == bytes(8) + turned(struct.pack("<HHI", 0, 0, 0)) and at(40) == b"\xff\xff" + bytes(6) + turned(struct.pack("<HHI", 31 << 11, 31 << 11, 0)), (at(0).hex(), at(40).hex())
(flags, start, _, _, *look), form = other["normal"]
assert flags == 0 and form == 32 and [round(b / 10) for b in (pixels[start + 1], pixels[start + 9])] == [10, 20], pixels[start:start + 16].hex()  # stages have green first
print("stages from the PS3 game: as expected")
