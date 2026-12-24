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


def structure(magic, entries, room=64):
    """An .spr file. entries: (type, name, description, program or list of elements). `room` is kept free behind each program, as the longer ones of the PS3 have it."""
    names, body, lists = bytearray(b"\0"), bytearray(), {}
    def name(text):
        if text.encode() + b"\0" not in names: names.extend(text.encode() + b"\0")
        return names.find(text.encode() + b"\0")
    for kind, text, description, extra in entries:
        body += bytes(-len(body) % 16)
        if kind in ("VSHD", "PSHD"):
            start = len(body)
            body += extra + bytes(room)
            body += bytes(-len(body) % 16)
            description = u32(0, start, start, len(extra)) + description
        if kind == "VBUF":
            description += u32(len(body) + 32)
            assert len(description) == 32
        at = len(body)
        body += description
        if kind == "VBUF": body += b"".join(struct.pack(">IIHHHHI", 0, name("x"), 0, 0, *element) for element in extra)
        lists.setdefault(kind, []).append(u32(0, 0, name(text), at, len(description), 0, 0, 0))
    names += bytes(-len(names) % 16)
    types = b"".join(kind.encode() + u32(0, len(rows)) for kind, rows in lists.items())
    types += bytes(-len(types) % 16)
    rows = b"".join(b"".join(rows) for rows in lists.values())
    return magic + u32(0, len(lists), 0, 0, len(types), len(names), len(rows)) + bytes(0x20) + types + bytes(names) + rows + bytes(body)


def entries_of(data):
    """Type, name, description and where positions count from, of all that an .spr file has"""
    types, names, texts, rows = (struct.unpack_from(">I", data, at)[0] for at in (8, 0x14, 0x18, 0x1c))
    texts += 0x40 + names; base = texts + rows; at = texts
    for i in range(types):
        for _ in range(struct.unpack_from(">I", data, 0x48 + i * 12)[0]):
            text, start, size = struct.unpack_from(">III", data, at + 8); at += 32
            yield data[0x40 + i * 12:0x44 + i * 12].decode(), data[0x40 + names + text:].split(b"\0")[0].decode(), data[base + start:base + start + size], base


def parts_of(data):
    """Name -> content of a packed file that is not compressed"""
    rows = [(struct.unpack_from(">II", data, at), data[at + 16:at + 48]) for at in range(16, 16 + 48 * struct.unpack_from(">I", data, 8)[0], 48)]
    return {name.rstrip(b"\0").decode("latin1"): data[start:start + size] for (start, size), name in rows}


def place(x, y, width, shift):
    """Where a block is in a tiled texture."""
    inner = ((x & 7) + (y & 14) * 4) << shift
    part = (((y & 1) << 4 | inner & 15) + (inner & ~15) * 2) + ((width // 32 * (y // 32) + x // 32) << shift + 7)
    return (part & 63 | (((x >> 3) + (y >> 2 & 2)) * 64 & 255) | (y & 16) << 7) + (part & ~511) * 8 + (part & 448) * 4


def texture(start, size, width, height, mips, form): return u32(0, start, 0, size) + struct.pack(">HHHH", width, height, 1, mips) + bytes(8) + bytes([form, 0, 0, 0])


# Every block of this is another one. PS3 textures have their words the other way round.
def numbers(count, size): return b"".join(struct.pack(">HH", i >> 16, i & 0xffff) * (size // 4) for i in range(count))


def turned(data): return b"".join(data[i:i + 2][::-1] for i in range(0, len(data), 2))


def blocks(pixels, start, across, down, left=0, top=0):
    """One size of a tiled texture with blocks of 8 bytes, `across` times `down` of them, that lies at `left` and `top` in its page."""
    width = left + across + 31 & ~31
    return b"".join(pixels[start + place(left + x, top + y, width, 3):][:8] for y in range(down) for x in range(across))
