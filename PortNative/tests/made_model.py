"""A made-up model of the game and how to read one, for the checks of the converters."""
import struct

le, be = lambda *n: struct.pack(f"<{len(n)}I", *n), lambda *n: struct.pack(f">{len(n)}I", *n)
name64 = lambda text: text.encode().ljust(64, b"\0")
at = lambda x, y, z: (1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, y, z, 1)
row = lambda place, matrix: tuple(sum(v * matrix[i * 4 + j] for i, v in enumerate((*place, 1))) for j in range(3))


def dds(kind, width, height, blocks): return b"DDS " + le(124, 0x1007, height, width, 0, 0, 1) + bytes(44) + le(32, 4) + kind + bytes(40) + blocks


def structure(rest, drawn=False):
    """A model of the game with one mesh; `rest`: where its bones are; `drawn`: whether the scene has that mesh."""
    names, data = b"\0", b""
    def name(text):
        nonlocal names
        names += text.encode() + b"\0"
        return len(names) - len(text) - 1
    def add(piece):
        nonlocal data
        data += bytes(-len(data) % 16)
        data += piece
        return len(data) - len(piece)
    floats = lambda *n: struct.pack(f">{len(n)}f", *n)
    ramp, skin, model, mesh, shape = name("ramp"), name("skin"), name("|model"), name("bodyShape:SKIN"), name("bodyShape")
    kinds = add(be(0, 0, 0, 11 << 16 | 32, 0) + be(0, 0, 2 << 16, 11 << 16 | 32, 16) + be(0, 0, 6 << 16, 8 << 16 | 32, 128) + be(0, 0, 7 << 16, 2 << 16 | 32, 144) + be(0, name("map1"), 5 << 16, 9 << 16 | 8, 256))
    tag = lambda text: int.from_bytes(text, "big")
    bones = add(be(0, len(rest), 0, 24, 24, 24) + b"".join(floats(*m) for m in rest))
    material = add(be(name("[MATERIAL]"), add(be(name("SKIN"), 0, 2, name("COLORMAP"), name("map1"), 0, name("TOONMAP"), name("map1"), 0)), 36, 0, 0)) if drawn else 0
    body = be(name("|model|SKIN:SKIN"), add(be(1, name("mesh"), mesh, 0, name("|model|SKIN"))), 20, 1, material) if drawn else b""
    nodes = add(body + be(model, add(be(1, name("transform"), 0, 0, 0)), 20, 0, 0))
    entries = [(b"TX2D", [(ramp, be(0x80, 0, 0, 0x1000, 0x1000001, 0x10001, 0, 0xa72d0a80, 0), b""), (skin, be(2, 0x1000, 0, 0x6000, 0x1000100, 0x10001, 0, 0xa7280a80, 8 << 24), b"")]),
               (b"MTRL", [(name("SKIN"), floats(*[.5] * 28) + be(name("COLORMAP"), skin, name("TOONMAP"), ramp, *[0] * 16), b"")]),
               (b"SHAP", [(shape, floats(*[0] * 12), be(name("DbzShapeInfo"), add(be(3)), 4, 0, 0))]), (b"VBUF", [(mesh, be(4, 0, 0, 288, 4, 0x60000, 0x50005, kinds), b"")]),
               (b"SCNE", [(name("scene"), b"", be(name("[NODES]"), 0, 0, 1 + bool(drawn), nodes))])]
    table = b""
    for kind, list_ in entries:
        for i, (own, body, rows) in enumerate(list_): table += be(tag(kind), i, own, add(body), len(body), len(rows) // 20, add(rows), 0)
    table += be(tag(b"BONE"), 0, name("root"), bones, 24 + 64 * len(rest), 0, 0, 0)
    types = b"".join(be(tag(kind), 0x10002, len(list_)) for kind, list_ in entries) + be(tag(b"BONE"), 0x10002, 1)
    types, names = types + bytes(-len(types) % 16), names + bytes(-len(names) % 16)
    return b"SPR3" + be(65537, 6, 0, 0, len(types), len(names), len(table), len(data), 0, 288, 0, 0x7000, 0, 0, 0) + types + names + table + data


class Read:
    """The converted model, by the names of its things."""
    def __init__(self, spr, vertices, pixels):
        u = lambda place, n=1: struct.unpack_from(f">{n}I", spr, place)
        text = lambda place: spr[names + place:spr.index(b"\0", names + place)].decode()
        head = u(0, 16)
        names, entries = 64 + head[5], 64 + head[5] + head[6]
        self.data = data = entries + head[7]
        assert head[10] == len(vertices) and head[12] == len(pixels) and data + head[8] == len(spr), head
        self.u, self.text, self.vertices, self.things = u, text, vertices, {}
        for i in range(head[2]):
            for n in range(u(72 + i * 12)[0]):
                e = u(entries, 8)
                assert e[1] == n and e[3] + e[4] <= head[8]
                self.things[spr[entries:entries + 4].decode(), text(e[2])] = e
                entries += 32
    def words(self, *thing): return self.u(self.data + self.things[thing][3], self.things[thing][4] // 4)
    def rows(self, place, count): return [self.u(self.data + place + i * 20, 5) for i in range(count)]
    def corners(self, mesh):
        """each vertex of the strip: place, normal, [(weight, bone)], uv"""
        _, _, start, size, count, strip, kinds, list_ = self.words("VBUF", mesh)
        assert strip == 0x60000 and start + size <= len(self.vertices)
        out = [([], [], [], [], []) for _ in range(count)]
        for _, _, use, form, place in self.rows(list_, kinds & 0xffff):
            for i in range(count):
                out[i][{0: 0, 2: 1, 6: 2, 7: 3, 5: 4}[use >> 16]].append(struct.unpack_from({11: ">4f", 8: ">f", 2: ">I", 9: ">2f"}[form >> 16], self.vertices, start + place + i * (form & 0xffff)))
        return [(p[0][:3], n[0][:3], [(w[0], b[0]) for w, b in zip(weights, bones) if w[0]], uv[0]) for p, n, weights, bones, uv in out]


def pack(name, data):
    """a file of the game with one part"""
    return struct.pack(">4s3I", b"STPK", 1, 1, 16) + struct.pack(">4I32s", 64, len(data), 0, 0, name) + data
