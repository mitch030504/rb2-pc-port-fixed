"""Which functions of the game the original port replaces, and where they are in the first USA release.
Usage: game_hooks.py EXE rb2_init.cpp source_map.tsv out.tsv   (rb2_init.cpp is made by Game/build.sh). Addresses only, no code.
The original is made from Rev 1. Both versions have the same functions in the same order, so runs of 6 equal function sizes line them up.
ponytail: about 1 in 10 functions has no counterpart ("-"); those need a look by hand."""
import bisect, collections, re, struct, sys
exe = open(sys.argv[1], "rb").read()
pe = struct.unpack_from("<I", exe, 0x3C)[0]
base = struct.unpack_from("<Q", exe, pe + 48)[0]
runs, run = [], []
for phase in (0, 8):  # the table of (address in the game, address in the exe)
    for guest, host in struct.iter_unpack("<QQ", exe[phase:phase + (len(exe) - phase) // 16 * 16]):
        if 0x82100000 <= guest < 0x83000000 and base < host < base + 0x10000000: run.append((guest, host))
        elif run: runs.append(run); run = []
table = max(runs, key=len)
rev1 = [g for g, _ in table]
first = [int(a, 16) for a in re.findall(r"\{ 0x([0-9A-F]{8}), sub_", open(sys.argv[2]).read())]
a, b = ([y - x for x, y in zip(v, v[1:])] for v in (rev1, first))
where = collections.defaultdict(list)
for i in range(len(b) - 6): where[tuple(b[i:i + 6])].append(i)
pair, i, j = {}, 0, 0
while i < len(a) - 6:
    near = [p for p in where.get(tuple(a[i:i + 6]), []) if j <= p < j + 400]
    if not near: i += 1; continue
    k = near[0]
    while i < len(a) and k < len(b) and a[i] == b[k]: pair[rev1[i]] = first[k]; i += 1; k += 1
    if i < len(rev1) and k < len(first): pair[rev1[i]] = first[k]
    j = k
line = {}
for row in open(sys.argv[3]).read().splitlines()[1:]:
    address, _, file, number, *_ = row.split("\t")
    if number: line.setdefault(int(address, 16), f"{file.split('/')[-1]}:{number}")
rows = [(g, h) for g, h in table if h < 0x140500000 and 0x82120000 <= g < 0x825F0000]  # outside of it are the Xbox graphics and system libraries
with open(sys.argv[4], "w") as out:
    out.write("rev1\tfirst_release\texe\tsource\n")
    for g, h in rows: out.write(f"{g:08x}\t{pair[g]:08x}\t{h:x}\t{line.get(h, '')}\n" if g in pair else f"{g:08x}\t-\t{h:x}\t{line.get(h, '')}\n")
print(len(rev1), "functions,", len(pair), "lined up;", len(rows), "replaced,", sum(g in pair for g, _ in rows), "of them lined up")
