#!/usr/bin/env python3
"""check_more_models.py CHECK_MODELS: made-up .szchar, .szshade, .utfur and .xv2anim files, as the original port's readers want them, on a made-up
model of the game. No real one was at hand."""
import math, pathlib, random, struct, subprocess, sys, tempfile
from made_model import Read, at, dds, le, name64, pack, row, structure

floats, halves = lambda *n: struct.pack(f"<{len(n)}f", *n), lambda *n: struct.pack(f"<{len(n)}e", *n)
short = lambda text: struct.pack("<H", len(text)) + text.encode()
NONE = 0xFFFFFFFF
PLACE, NORMAL, BONES, WEIGHTS, UV = (0, 6), (2, 31), (3, 30), (4, 28), (5, 34)  # what each is to the shader, and its form
DXT1, DXT1_SRGB, BC7_SRGB, RGBA_SRGB = 71, 72, 99, 29


def szfx(vertices, draws, pictures, version=4):
    """vertices: lists of rows (place, normal, bones, weights, uv); draws: (list, indices or None, first, blend, strip, pictures); pictures: (width, height, form, data)"""
    blobs = [b"VS", b"PS"]
    def blob(data):
        blobs.append(data)
        return len(blobs) - 1
    streams = []
    for rows in vertices:
        body = b"".join(floats(*p) + struct.pack("<4b", *(round(v * 127) for v in (*n, 0))) + bytes(b) + bytes(round(v * 255) for v in w) for p, n, b, w, _ in rows)
        streams.append((blob(body), blob(b"".join(halves(*uv) for *_, uv in rows)), len(rows)))
    textures = b"".join(le(w, h, form, 1, blob(data)) for w, h, form, data in pictures)
    inputs = b"".join(le(what, form, list_, place, 0) for (what, form), list_, place in ((PLACE, 0, 0), (NORMAL, 0, 12), (BONES, 0, 16), (WEIGHTS, 0, 20), (UV, 1, 0)))
    buffers, slots = (4, 16) if version == 4 else (3, 8)
    table = b""
    for list_, order, first, blend, strip, used in draws:
        body, uv, count = streams[list_]
        table += le(0) + bytes((blend, strip, 0, 0)) + le(count, NONE if order is None else blob(le(*order)), 0 if order is None else len(order) - first) + (le(first) if version == 4 else b"")
        table += le(body, uv, *[NONE] * (buffers - 2)) + le(24, 4, *[0] * (buffers - 2)) + le(*[NONE] * (12 + slots)) + le(*used, *[NONE] * (slots - len(used))) + bytes(20 + (640 if version >= 3 else 0))
    ranges, data = b"", b""
    for one in blobs:
        ranges += le(len(data), len(one))
        data += one + bytes(-len(one) % 16)
    out = b"SZFX" + le(version, 0, 1, len(blobs), 1, len(pictures), len(draws)) + floats(*at(0, 0, 0)) + bytes(16) + ranges + le(0, 1, 5) + inputs + textures + table + le(1) + (bytes(16) if version >= 2 else b"") + bytes(12)
    return out + bytes(-len(out) % 16) + data


def szch(part, bones, binds, clips=(), follow=None, shades=None):
    """bones: (parent, place, turn); binds: for each draw (bone, matrix); clips: (name, mode, [[(turn, place or None) for each bone] for each frame]); follow: ([(bone of the game, matrix)], matrix)"""
    out = b"SZCH" + le(1, len(part)) + part
    out += bytes(-len(out) % 16) + floats(*at(0, 0, 0)) + le(len(bones)) + b"".join(le(parent & NONE) + floats(*place, *turn) for parent, place, turn in bones)
    out += le(len(binds)) + b"".join(le(len(list_)) + b"".join(le(bone) + floats(*matrix) for bone, matrix in list_) for list_ in binds) + le(len(clips))
    for name, mode, frames in clips:
        out += short(name) + bytes((mode,)) + floats(60) + le(len(frames), len(frames[0])) + b"".join(struct.pack("<2H", i, place is not None) for i, (_, place) in enumerate(frames[0]))
        out += b"".join(halves(*turn) + (floats(*place) if place else b"") for frame in frames for turn, place in frame)
    if follow: out += b"FOLW" + le(len(bones)) + b"".join(le(node) + floats(*matrix) for node, matrix in follow[0]) + floats(*follow[1])
    out += b"EYES" + le(1, 7, 7, 5) + b"12345\0\0\0" + le(1) + bytes(16) + le(2) + bytes(24) + le(1) + short("eye") + bytes(20) + b"NAME" + le(1) + short("name")
    return out + (b"BRDG" + le(len(shades)) + b"".join(le(*s) for s in shades) if shades else b"")


def utfur(shells, numbers, meshes, pictures):
    return (b"UTFR" + le(1, shells) + floats(*numbers) + le(len(meshes)) + b"".join(short("mesh") + le(*m) for m in meshes) + le(len(pictures))
            + b"".join(short(name) + le(1, w, h) + bytes(pixel) * (w * h) for name, w, h, pixel in pictures))


def pixels(file, picture):
    """the first block of a picture of the converted model, as colours: DXT1, or the second half of DXT5"""
    size = 16 if picture[8] >> 24 & 63 == 24 else 8
    block = b"".join(file[picture[1] + i:picture[1] + i + 2][::-1] for i in range(0, size, 2))
    colour = lambda c: ((c >> 11) * 255 // 31, (c >> 5 & 63) * 255 // 63, (c & 31) * 255 // 31)
    return colour(struct.unpack_from("<H", block, size - 8)[0]), block[0] if size == 16 else None


NEAR = lambda a, b, off=1e-3: len(a) == len(b) and all(abs(x - y) <= off for x, y in zip(a, b))
UP, STILL = (0, 0, 1), (0, 0, 0, 1)
QUARTER = (0, 0, math.sqrt(.5), math.sqrt(.5))  # round z
REST = [at(0, 0, 0), at(0, 5, 0)]
CARRIER = [structure(REST), bytes(288), b"\x11" * 0x1000 + bytes(0x6000)]
SQUARE = [((x, y, 0), UP, (0, 1, 0, 0), (1, 0, 0, 0), (x / 2, y)) for y in (0, 1) for x in (0, 1)]
HALF = [((x, y, 3), UP, (0, 1, 0, 0), (.6, .4, 0, 0), (0, 0)) for x, y in ((0, 0), (1, 0), (0, 1))]
SMALL, LARGE = (16, 16, DXT1_SRGB, b"\x00\xf8\x00\xf8\0\0\0\0" * 16), (64, 64, RGBA_SRGB, bytes((0, 255, 0, 40)) * 4096)
PICTURES = [SMALL, (256, 256, DXT1, bytes(256 * 128)), LARGE]
DRAWS = [(0, None, 0, 5, 1, []), (0, None, 0, 3, 1, [1, 0, 2]), (1, [9, 9, 0, 1, 2], 2, 0, 0, [2]), (1, [2, 1, 0], 0, 2, 0, [0])]
SZ_BONES = [(-1, (0, 1, 0), STILL), (0, (0, 1, 0), QUARTER)]
BINDS = [[(0, at(0, 0, 0)), (1, at(1, 0, 0))]] * 4
FOLLOW = ([(0, at(0, 1, 0)), (1, at(2, 0, 0))], at(0, 0, 0))
CLIPS = [("run", 0, [[(STILL, (0, 1, 0)), (STILL, None)], [(STILL, (0, 3, 0)), (QUARTER, None)], [(STILL, (0, 3, 0)), (QUARTER, None)]])]
CHAR = szch(szfx([SQUARE, HALF], DRAWS, PICTURES), SZ_BONES, BINDS, CLIPS, FOLLOW)

with tempfile.TemporaryDirectory() as temp:
    root = pathlib.Path(temp)
    def start(*words):
        done = subprocess.run([sys.argv[1], *map(str, words)], capture_output=True, encoding="utf-8", errors="replace")
        assert done.returncode in (0, 1) and not done.stderr, (done.returncode, done.stderr[-2000:])
        return done.returncode == 0, done.stdout.splitlines()
    def convert(kind, data, carrier=CARRIER):
        files = [root / n for n in ("a" + kind, "a.spr", "a.ioram", "a.vram")]
        for file, content in zip(files, (data, *carrier)): file.write_bytes(content)
        return (*start("convert", *files), [file.read_bytes() for file in files[1:]])
    look = lambda model, material: {model.text(use): model.text(picture) for use, picture in zip(*[iter(model.words("MTRL", material)[28:])] * 2) if use}
    def drawn(model):
        scene = model.rows(model.things["SCNE", "scene"][6], 1)[0]
        return [model.text(name) for name, *_ in model.rows(scene[4], scene[3])]

    # A model from Sparking! ZERO: a mesh once, whatever else it is drawn for; its largest picture with colours; bones where the file says.
    SHADERS = "its shaders are for a newer graphics card, so it has only its colours and the game's own light"
    for version in (4, 3, 2, 1):
        part = szfx([SQUARE, HALF], DRAWS if version == 4 else [d if d[1] is None else (d[0], d[1][d[2]:], 0, *d[3:]) for d in DRAWS], PICTURES, version)
        good, lost, files = convert(".szchar", szch(part, SZ_BONES, BINDS, CLIPS, FOLLOW))
        assert good and lost == ["1 of its 4 draws only darken what is behind them, which is left out", SHADERS], lost
        model = Read(*files)
        assert [n for kind, n in model.things if kind == "MTRL"] == ["SKIN", "xv2_0_twosided", "xv2_1_twosided"], list(model.things)
        square, half = model.corners("xv2_0Shape:xv2_0"), model.corners("xv2_1Shape:xv2_1")
        assert {(p, uv) for p, _, _, uv in square} == {((x, y + 1, 0), (x / 2, y)) for x in (0, 1) for y in (0, 1)} and all(NEAR(n, UP) and held == [(1, 0)] for _, n, held, _ in square), square
        for (p, _, held, _), (x, y, z) in zip(sorted(half), ((0, 0, 3), (0, 1, 3), (1, 0, 3))):
            first, second = row((x, y, z), at(0, 1, 0)), row((x + 1, y, z), at(2, 5, 0))
            assert NEAR(p, [a * .6 + b * .4 for a, b in zip(first, second)], .01) and NEAR([w for w, _ in sorted(held)], (.4, .6), .01), half
        clear, solid = (model.words("TX2D", look(model, f"xv2_{i}_twosided")["COLORMAP"]) for i in (1, 0))
        assert solid[4] == clear[4] == 64 << 16 | 64 and solid[0] == 2 and clear[0] == 0x22  # only one of them can be seen through
        assert pixels(files[2], solid) == ((0, 255, 0), None) and pixels(files[2], clear) == ((0, 255, 0), 40)
    good, lost, files = convert(".szchar", szch(szfx([SQUARE], [(0, [0, 1, 2, NONE, 1, 3, 2], 0, 5, 1, [0])], PICTURES), SZ_BONES, BINDS[:1]))
    assert good and lost[0].startswith("it does not say which bones") and len({p for p, *_ in Read(*files).corners("xv2_0Shape:xv2_0")}) == 4, lost
    # BC7 in its simplest form: one colour for all pixels, with 7 bits and one more for each part.
    def bc7(r, g, b, a): return sum(v << at for v, at in ((64, 0), (r >> 1, 7), (r >> 1, 14), (g >> 1, 21), (g >> 1, 28), (b >> 1, 35), (b >> 1, 42), (a >> 1, 49), (a >> 1, 56), (r & 1, 63), (r & 1, 64))).to_bytes(16, "little")
    for blend, seen in ((5, ((255, 255, 255), None)), (0, ((255, 255, 255), 101)), (1, ((255, 255, 255), 255))):
        files = convert(".szchar", szch(szfx([SQUARE], [(0, None, 0, blend, 1, [0])], [(64, 64, BC7_SRGB, bc7(255, 255, 255, 101) * 256)]), SZ_BONES, BINDS[:1], (), FOLLOW))[2]
        model = Read(*files)
        colour, alpha = pixels(files[2], model.words("TX2D", look(model, "xv2_0_twosided")["COLORMAP"]))
        assert colour == seen[0] and (alpha or 255) == (seen[1] or 255), (blend, colour, alpha)

    for wrong, error in ((b"SZCX" + CHAR[4:], "it is not a file of the original's converter"), (b"SZCH" + le(2) + CHAR[8:], "it has version 2, not 1"), (CHAR[:12] + b"SZFY" + CHAR[16:], "it has no draws"),
                         (szch(szfx([SQUARE], [(0, [0, 1, 4], 0, 5, 0, [0])], PICTURES), SZ_BONES, BINDS[:1]), "it needs a vertex that is not there"), (szch(szfx([SQUARE], DRAWS[1:2], PICTURES), SZ_BONES, BINDS), "it does not say which bones move its draws"),
                         (szch(szfx([SQUARE], DRAWS[1:2], PICTURES), SZ_BONES, [[(2, at(0, 0, 0))]]), "a draw of it needs a bone that is not there"), (CHAR[:-1], "it ends too early"), (szch(szfx([SQUARE], [], PICTURES), SZ_BONES, []), "there is nothing in it that can be shown")):
        assert convert(".szchar", wrong)[:2] == (False, [error]), (error, convert(".szchar", wrong)[:2])

    # Its own animation while the game plays one whose name ends so: bones of the game in the model, at a frame of the game's.
    (root / "chara_012_1p.szchar").write_bytes(CHAR)
    def pose(file, name, frame, frames):
        good, lines = start("clip", root / file, name, frame, frames)
        return good, lines[0], [None if line == "-" else [float(v) for v in line.split()] for line in lines[1:]]
    good, name, bones = pose("chara_012_1p.szchar", "anim_BTL_CMN_run.mb", 1, 99)
    assert good and name == "run" and NEAR(bones[0], at(0, 2, 0)) and bones[2:] == [None] * 6, bones  # back out of the bone's own space: one lower
    assert NEAR(bones[1], (0, 1, 0, 0, -1, 0, 0, 0, 0, 0, 1, 0, 0, 2, 0, 1)), bones  # turned, two to the left in its own space
    middle = pose("chara_012_1p.szchar", "x_run", .5, 99)[2]
    assert NEAR(middle[0], at(0, 1, 0)) and NEAR(middle[1][:2], (math.sqrt(.5),) * 2), middle
    assert pose("chara_012_1p.szchar", "x_run", 3, 99)[2] == pose("chara_012_1p.szchar", "x_run", 1, 5)[2]  # begins again
    assert pose("chara_012_1p.szchar", "run", 1, 99)[1] == "none" and pose("chara_012_1p.szchar", "anim_BTL_walk.mb", 1, 99)[1] == "none"

    def xv2anim(clips, bones=2):
        """clips: (name, mode, frames, [(bone, what, [(frame, numbers)])])"""
        out = b"XV2A" + le(1, bones, len(clips)) + floats(*at(0, 0, 9)) + floats(0, 1, 0, *STILL, 1, 1, 1) * bones
        for name, mode, frames, tracks in clips:
            out += name64(name) + name64("OTHER") + le(mode) + floats(frames) + le(len(tracks)) + b"".join(struct.pack("<2H", bone, what) + le(len(keys)) + b"".join(floats(frame, *(*v, 0)[:4]) for frame, v in keys) for bone, what, keys in tracks)
        return out
    MODEL = b"XV2H" + le(1, 2, 0, 0, 0, 0, 0, 0, 0) + b"".join(name64("b") + struct.pack("<ii32f", parent, node, *at(0, 1 + i, 0), *at(0, 5 * i, 0)) for i, (parent, node) in enumerate(((-1, 0), (0, 1))))
    TRACKS = [(0, 0, [(0, (0, 1, 0)), (10, (0, 11, 0))]), (0, 2, [(0, (1, 2, 1))]), (9, 0, [(0, (7, 7, 7))]), (1, 7, [(0, (7, 7, 7))])]
    ANIM = xv2anim([("run", 0, 11, TRACKS), ("jump", 1, 11, TRACKS), ("CMN_fall", 2, 11, TRACKS)])
    (root / "chara_013_1p.xv2char").write_bytes(MODEL), (root / "chara_013_1p.xv2anim").write_bytes(ANIM)
    def height(name, frame, frames): return pose("chara_013_1p.xv2anim", "anim_BTL_" + name + ".mb", frame, frames)[2][0][13]
    assert [height("run", 12, 99), height("jump", 50, 100), height("jump", 500, 100), height("CMN_fall", 12, 99), height("CMN_fall", 3, 99)] == [1, 4, 9, 9, 2]
    bones = pose("chara_013_1p.xv2anim", "anim_BTL_run.mb", 0, 99)[2]
    assert NEAR(bones[0], (1, 0, 0, 0, 0, 2, 0, 0, 0, 0, 1, 0, 0, -1, 9, 1)) and NEAR(bones[1], (1, 0, 0, 0, 0, 2, 0, 0, 0, 0, 1, 0, 0, 9, 9, 1)), bones  # the size goes on to the next bone
    for wrong, error in ((xv2anim([], 3), "it does not fit the .xv2char that it goes with"), (ANIM[:-1], "it says that it has 1 parts of a kind, which cannot be"), (b"XV2B" + ANIM[4:], "it is not an .xv2anim"),
                         (xv2anim([("a", 0, 9, [(0, 0, [(5, (0, 0, 0)), (4, (0, 0, 0))])])]), "an animation of it goes back in time")):
        (root / "chara_013_1p.xv2anim").write_bytes(wrong)
        assert pose("chara_013_1p.xv2anim", "anim_BTL_run.mb", 0, 9)[:2] == (False, error), error

    # Only another look for a mesh of the game, known by the places of its vertices.
    drawn_carrier = [structure(REST, True), b"".join(struct.pack(">8f", *p, 1, *n, 0) for p, n, *_ in SQUARE) + struct.pack(">8f", *[0] * 8) * 4 + b"".join(struct.pack(">2f", *uv) for *_, uv in SQUARE), CARRIER[2]]
    SHADE = szch(szfx([SQUARE, HALF], DRAWS, PICTURES), SZ_BONES, BINDS, (), None, [(256, 4), (256, 4), (256, 9), (0, 4)])
    good, lost, files = convert(".szshade", SHADE, drawn_carrier)
    assert good and lost == [SHADERS, "2 of its 4 draws are for a mesh that is not there", "1 of its 4 draws have no colours that can be used without its shaders"], lost
    model = Read(*files)
    assert files[1] == drawn_carrier[1] and look(model, "SKIN") == {"COLORMAP": "sz_picture_2", "TOONMAP": "ramp"} and drawn(model) == ["|model|SKIN:SKIN", "|model"]
    assert pixels(files[2], model.words("TX2D", "sz_picture_2")) == ((0, 255, 0), None) and model.words("TX2D", "skin") == model.words("TX2D", "ramp")  # nothing shows the old one
    assert convert(".szshade", szch(szfx([SQUARE], DRAWS[:1], []), [], [[]], (), None, [(8, 4)]), drawn_carrier)[:2] == (False, ["it is for another model than the one that it goes with"])
    assert convert(".szshade", CHAR, drawn_carrier)[:2] == (False, ["it does not say which meshes it is for"])

    # Fur: the mesh again and again, further and further out, and more and more of it can be seen through.
    HAIR = [("color", 32, 32, (200, 100, 0, 255)), ("strand", 32, 32, (0, 0, 0, 200)), ("root", 4, 4, (0,) * 4), ("strand_n", 4, 4, (0,) * 4)]
    FUR = utfur(12, (.01, 2, 0, .5, .4, .5, 1), [(256, 0)], HAIR)
    good, lost, files = convert(".utfur", FUR, drawn_carrier)
    assert good and lost == ["its fur has the game's own light", "6 layers of fur stand for its 12"], lost
    model = Read(*files)
    assert drawn(model) == ["|model|SKIN:SKIN", *[f"|model|fur_0_{i}{end}" for i in range(6) for end in (f":fur_0_{i}", "")], "|model"] and look(model, "SKIN")["COLORMAP"] == "skin"
    seen = []
    for i in range(6):
        shell = model.corners(f"fur_0_{i}Shape:fur_0_{i}")
        assert [NEAR(p, (x, y, .02 * (i + 1))) and n == UP for (p, n, *_), ((x, y, _), *_) in zip(shell, SQUARE)] == [True] * 4, shell
        assert all(0 < u < 1 and 0 < v < 1 for *_, (u, v) in shell) and shell[0][3] < shell[3][3]
        assert look(model, f"fur_0_{i}") == {"COLORMAP": f"fur_0_{i}", "TOONMAP": "ramp"} and model.words("TX2D", f"fur_0_{i}")[0] == 0x22
        seen.append(pixels(files[2], model.words("TX2D", f"fur_0_{i}")))
    assert all(NEAR(colour, [v * (.5 + (i + 1) / 12) for v in (200, 100, 0)], 9) for i, (colour, _) in enumerate(seen)), seen
    alpha = [200 / 255 - max((i + 1) / 6 - .5, 0) / .5 * .6 for i in range(6)]
    assert all(abs(a - (1 - (1 - b) ** 2) * 255) < 1.5 for (_, a), b in zip(seen, alpha)), (seen, alpha)  # each stands for two
    for wrong, error in ((utfur(12, (.01, 2, 0, .5, .4, .5, 1), [(256, 4)], HAIR), "it is for another model than the one that it goes with"), (utfur(0, (0,) * 7, [], []), "it has no fur"),
                         (utfur(12, (.01, 2, 0, .5, .4, .5, 1), [(256, 0)], HAIR[1:]), "it has no pictures of the fur"), (FUR[:-1], "it ends too early"), (utfur(12, (.01, 0, 0, .5, .4, .5, 1), [(256, 0)], HAIR), "its fur has no size")):
        assert convert(".utfur", wrong, drawn_carrier)[:2] == (False, [error]), (error, convert(".utfur", wrong, drawn_carrier)[:2])

    # Beside the files of the game: a costume has one look, and what is not used says why.
    def put(name, data):
        (root / "M" / name).parent.mkdir(parents=True, exist_ok=True)
        (root / "M" / name).write_bytes(data)
    for number, (name, data) in enumerate(((b"a.ioram", drawn_carrier[1]), (b"a.spr", drawn_carrier[0]), (b"a.vram", CARRIER[2]))): put(f"game/{number}", pack(name, data))
    run = lambda: start(root / "M")[1]
    put("Characters/x/chara_012_1p.utfur", FUR), put("Characters/x/chara_012_1p.xv2anim", ANIM)
    lines = run()
    assert any(line.startswith("xv2_model_used chara_012_1p.utfur: is costume 1 of 12") for line in lines) and "model_file_ignored chara_012_1p.xv2anim: there is no .xv2char that it goes with" in lines, lines
    put("Characters/x/chara_012_1p.szchar", CHAR)
    lines = run()
    assert any(line.startswith("xv2_model_used chara_012_1p.szchar: ") for line in lines) and "model_file_ignored chara_012_1p.utfur: the model that it goes with already has another look" in lines, lines

    # Damaged files: each is used or refused with a message, and none stops the program.
    chance = random.Random(5)
    def damage(data):
        data = bytearray(data[:chance.randrange(len(data) + 1)] if chance.random() < .15 else data)
        for _ in range(chance.randrange(1, 4) if data else 0):
            place = chance.randrange(len(data)) if chance.random() < .3 else chance.randrange(min(len(data), 2000))
            if chance.random() < .5: data[place] = chance.randrange(256)
            else: data[place:place + 4] = le(chance.choice((0, 1, 0xFFFF, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFF)))
        return bytes(data)
    LIGHT = szch(szfx([SQUARE, HALF], DRAWS, [SMALL, SMALL, SMALL]), SZ_BONES, BINDS, CLIPS, FOLLOW, [(256, 4), (256, 4), (256, 9), (0, 4)])
    for kind, data in ((".szchar", LIGHT), (".szshade", LIGHT), (".utfur", FUR)):
        results = [convert(kind, damage(data), drawn_carrier)[:2] for _ in range(250)] + [convert(kind, data, [damage(drawn_carrier[0]), *drawn_carrier[1:]])[:2] for _ in range(150)]
        assert all(good or len(lines) == 1 for good, lines in results) and 40 < sum(good for good, _ in results) < 390, (kind, sum(good for good, _ in results))
    for file, data in (("chara_012_1p.szchar", LIGHT), ("chara_013_1p.xv2anim", ANIM)):
        for _ in range(250):
            (root / file).write_bytes(damage(data))
            pose(file, "anim_BTL_run.mb", 1, 9)
print("all as expected")
