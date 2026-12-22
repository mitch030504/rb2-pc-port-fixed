"""Lists the C++ classes of the exe with their base classes and virtual functions, from MSVC's type information.
Usage: python3 -I classes.py "Raging Blast 2.exe" [TEXT IN NAME] > classes.tsv"""
import re, struct, sys

data = open(sys.argv[1], "rb").read()
want = sys.argv[2] if len(sys.argv) > 2 else "@rb2@@"
pe = struct.unpack_from("<I", data, 60)[0]
count, opt = struct.unpack_from("<H", data, pe + 6)[0], struct.unpack_from("<H", data, pe + 20)[0]
base = struct.unpack_from("<Q", data, pe + 48)[0]
sections = []
for i in range(count):
    at = pe + 24 + opt + i * 40
    size, rva, raw, offset = struct.unpack_from("<IIII", data, at + 8)
    sections.append((data[at:at + 8].rstrip(b"\0"), rva, raw, offset))

def to_offset(rva):
    return next((o + rva - v for _, v, raw, o in sections if v <= rva < v + raw), None)

def to_rva(offset):
    return next((offset - o + v for _, v, raw, o in sections if o <= offset < o + raw), None)

text = next((v, v + raw) for n, v, raw, _ in sections if n == b".text")

def name(rva):  # of a type descriptor
    at = to_offset(rva)
    return data[at + 16:data.index(b"\0", at + 16)].decode("latin1")

def readable(n):
    m = re.fullmatch(r"\.\?A[VU]([\w@]+)@@", n)
    return "::".join(reversed(m[1].split("@"))) if m else n

types = {to_rva(m.start() - 16): m[0][:-1].decode("latin1") for m in re.finditer(rb"\.\?A[VU][^\0]{2,300}\0", data)}
print("class\tbases\tvtable\tfunctions")
seen = set()
for _, rva, raw, offset in sections:
    for at in range(offset & ~3, offset + raw - 24, 4):
        # Complete object locator: signature 1, offset, cd offset, type, hierarchy, itself.
        if struct.unpack_from("<I", data, at)[0] != 1: continue
        _, this, _, kind, tree, own = struct.unpack_from("<6I", data, at)
        if own != to_rva(at) or kind not in types or want not in types[kind]: continue
        h = to_offset(tree); n, array = struct.unpack_from("<II", data, h + 8)
        bases = [readable(name(struct.unpack_from("<I", data, to_offset(struct.unpack_from("<I", data, to_offset(array) + 4 * i)[0]))[0])) for i in range(1, n)]
        pointer = data.find(struct.pack("<Q", base + own))
        while pointer != -1:
            table, functions = pointer + 8, []
            while True:
                f = struct.unpack_from("<Q", data, table + 8 * len(functions))[0] - base
                if not text[0] <= f < text[1]: break
                functions.append(f"{f + base:x}")
            key = (types[kind], pointer)
            if functions and key not in seen:
                seen.add(key); print(readable(types[kind]) + (f"+{this}" if this else ""), ", ".join(bases), f"{to_rva(table) + base:x}", " ".join(functions), sep="\t")
            pointer = data.find(struct.pack("<Q", base + own), pointer + 8)
