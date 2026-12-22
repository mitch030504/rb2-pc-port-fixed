"""Makes files laid out like a PS3 character's _i, _s and _v files, with random textures, materials and animations."""
import struct

FORMATS = [0, 8, 15, 24, 31, 32, 39]
u32 = lambda *values: struct.pack(f">{len(values)}I", *values)


def pack(parts, alignment=0x80):
    at = 0x10 + 0x30 * len(parts)
    head, body = b"STPK" + u32(1, len(parts), alignment), b""
    for name, data in parts:
        gap = -at % 16
        body += bytes(gap) + data
        head += u32(at + gap, len(data), 5, 6) + name.encode().ljust(32, b"\0")[:32]
        at += gap + len(data)
    return head + body


def compress(rng, data, big=True):
    number = (lambda n: struct.pack(">I", n)) if big else (lambda n: struct.pack("<I", n))
    word = (lambda w: w) if big else (lambda w: w[::-1])
    out = b"STPZ" + u32(1, 8, 16) + word(b"SCD0") + number(len(data)) + bytes(8)
    step = rng.choice([64, 1000, 0x8000])
    for start in range(0, len(data), step):
        block, packed, at = data[start:start + step], b"", 0
        while at < len(block):
            length, distance = 0, 0
            for d in (1, 2, 4, 16, 64, 255):
                n = 0
                while d <= at and n < 127 and at + n < len(block) and block[at + n] == block[at + n - d]: n += 1
                length, distance = max((length, distance), (n, d))
            if length > 2: packed += bytes([length * 2 + 1, distance])
            else:
                length = min(rng.randrange(1, 127), len(block) - at)
                packed += bytes([length * 2]) + block[at:at + length]
            at += length
        out += word(b"SCL0") + number(len(block)) + number(len(packed) + 16) + bytes(4) + packed
    return out


def texture_size(width, height, form, mips):
    size = 0
    for _ in range(max(mips, 1)):
        size += width * height * 4 if form == 0 else max(1, (width + 3) // 4) * max(1, (height + 3) // 4) * (8 if form in (8, 15) else 16)
        width, height = max(1, width >> 1), max(1, height >> 1)
    return size


def animation(rng):
    count, base = rng.choice([3, 4, 10]), rng.choice([0, 16, 0x1000, 0x7fff0000]) + rng.choice([0] * 9 + [1])
    state = rng.choice([0, 1, 1, 1, 1, 2])
    words = [state, 0, base + 12] + [rng.choice([base + rng.randrange(count * 4), base - 1 & 0xffffffff, base + count * 4, rng.randrange(2**32)]) & 0xffffffff for _ in range(count - 3)]
    return u32(*words)


def structure_and_pixels(rng, damaged=True):
    """damaged: sometimes with wrong sizes or unknown formats"""
    names, places, pixels, descriptions = bytearray(b"\0"), {}, bytearray(), bytearray()

    def name(text):
        if text not in places:
            places[text] = len(names)
            names.extend(text.encode() + b"\0")
        return places[text]

    def describe(data):
        descriptions.extend(bytes(-len(descriptions) % 4) + data)
        return len(descriptions) - len(data)

    lists, ramps = {}, []
    if rng.random() < .8 or name("TOONMAPS") < 0: name("TOONMAP")
    for i in range(rng.choice([1, 2, 5])):
        ramp = rng.random() < .3
        form = 0 if ramp else rng.choice(FORMATS + [7, 25, 60] * damaged)
        width, height = (rng.choice([16, 256]), 1) if ramp else (rng.choice([1, 3, 4, 16, 60, 64, 100, 128, 129, 130, 256, 512]) for _ in range(2))
        mips = rng.choice([0, 1, 1, 2, 4, 9])
        size = texture_size(width, height, form, mips) + rng.choice([0] * 12 + [4, -4] * damaged)
        text = rng.choice(["Tex", "ramp", "RAMP"]) + str(i)
        if ramp: ramps.append(text)
        pixels += bytes(-len(pixels) % rng.choice([1, 0x80, 0x1000, 0x1000, 0x1000]))
        start = len(pixels)
        pixels += b"".join(bytes([255] + [rng.randrange(256)] * 3) for _ in range(size // 4)) if ramp and rng.random() < .8 else rng.choice([rng.randbytes, lambda n: bytes(rng.choice(b"\0\x11\xff") for _ in range(n))])(max(size, 0))
        flags = rng.choice([0, 0x80, 0x1234, 0xffffffc0])
        lists.setdefault(b"TX2D", []).append((name(text), describe(struct.pack(">IIIIHHHH8sB3s", flags, start, 0, max(size, 0), width, height, 1, mips, b"", form, b"")), 0x24))
    for _ in range(rng.choice([0, 1, 3])):
        slots = [(name(rng.choice(["TOONMAP", "TOONAMP", "INCANDESCENCEMAP_RAMP", "COLORMAP0", "INCANDESCENCEMAP_RAMP"])), name(rng.choice((ramps + ["Tex0"]) if rng.random() < .9 else ["none"]))) if rng.random() < .4 else (0, 0) for _ in range(10)]
        body = bytes(0x70) + b"".join(u32(*slot) for slot in slots)
        lists.setdefault(b"MTRL", []).append((name("material"), describe(body), rng.choice([len(body)] * 6 + [0xbf, 0x100000] * damaged)))
    if rng.random() < .4 * damaged:
        for _ in range(rng.choice([1, 2])):
            body = animation(rng)
            lists.setdefault(b"DRVN", []).append((name("anim"), describe(body), rng.choice([len(body)] * 8 + [8, 0x100000])))
    if rng.random() < .3: lists[b"SHAP"] = [(name("shape"), describe(b"shape..."), 8)] * 3
    kinds = list(lists)
    rng.shuffle(kinds)
    types = b"".join(kind + u32(0, len(lists[kind])) for kind in kinds)
    entries = b"".join(u32(0, 0, text, at, size, 0, 0, 0) for kind in kinds for text, at, size in lists[kind])
    names += bytes(-len(names) % 16)
    magic = rng.choice([b"SPRP"] * 12 + [b"SPR\0", b"SPR3"])
    head = magic + u32(0, len(kinds), 0, 0, len(types), len(names), len(entries), 0, 0, 0, 0, len(pixels), 0, 0, 0)
    return head + types + names + entries + descriptions, bytes(pixels)


def character_files(rng, name="304_goku_1p"):
    """File name -> content"""
    structure, pixels = structure_and_pixels(rng)
    parts = {"i": [("goku_ps3.ioram", b"\1" * 64)], "s": [("goku_ps3.spr", structure)], "v": [("goku_ps3.vram", pixels)]}
    if rng.random() < .2: parts["s"].insert(0, ("goku_ps3.dat", b"other"))
    if rng.random() < .1: parts["v"][0] = ("GOKU_PS3.VRAM", pixels)
    if rng.random() < .05: parts["v"][0] = ("goku_ps3.dat", pixels)
    files = {}
    for letter, content in parts.items():
        data = pack(content, rng.choice([0, 0x10, 0x80, 0x100, 0x800, 0x1000]))
        if rng.random() < .1:
            data = bytearray(data)
            for _ in range(2): data[rng.randrange(4, min(len(data), 600))] = rng.choice([0, 1, 255])
            data = bytes(data)
        if rng.random() < .5 and len(data) < 200_000: data = compress(rng, data, rng.random() < .5)
        if rng.random() < .03: data = data[:rng.randrange(1, len(data))]
        files[f"{name}_{letter}.pak"] = data
    if rng.random() < .05: files.pop(rng.choice(list(files)))
    return files
