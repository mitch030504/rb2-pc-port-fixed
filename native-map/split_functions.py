"""Split "Raging Blast 2.exe" into recompiled-game functions and everything else.
Usage: split_functions.py <exe> <out.tsv>   Lists non-game functions; addresses only, no code.
Uses the recompiler's guest-address -> host-address table and folds chained unwind fragments into their parent.
ponytail: "other" still mixes port code with rexglue, ImGui, FFmpeg and CRT; needs library matching to go further."""
import bisect, collections, struct, sys
b = open(sys.argv[1], 'rb').read()
pe = struct.unpack_from('<I', b, 0x3c)[0]
n, opt = struct.unpack_from('<H', b, pe + 6)[0], struct.unpack_from('<H', b, pe + 20)[0]
base = struct.unpack_from('<Q', b, pe + 48)[0]
secs = {}
for i in range(n):
    s = b[pe + 24 + opt + 40 * i:][:40]
    vs, va, rs, rp = struct.unpack_from('<IIII', s, 8)
    secs[s[:8].rstrip(b'\0').decode()] = (va, min(vs, rs), rp)
def off(rva):
    return next(rp + rva - va for va, sz, rp in secs.values() if va <= rva < va + sz)
va, sz, rp = secs['.pdata']
F = {f[0]: f for f in (struct.unpack_from('<III', b, rp + i) for i in range(0, sz - 11, 12)) if f[0]}
starts = sorted(F)
def root(f):
    for _ in range(64):
        o = off(f[2])
        if not (b[o] >> 3) & 4: return f[0]
        f = struct.unpack_from('<III', b, o + 4 + 2 * ((b[o + 2] + 1) & ~1))
    raise ValueError('unwind chain too deep')
size = collections.Counter()
owner = {}
for s, f in F.items():
    owner[s] = root(f); size[owner[s]] += f[1] - f[0]
tva, tsz, _ = secs['.text']
lo, hi = base + tva, base + tva + tsz
dva, dsz, drp = secs['.data']
q = struct.unpack_from('<%dQ' % (dsz // 8), b, drp)
runs = []
for phase in (0, 1):
    run = []
    for i in range(phase, len(q) - 1, 2):
        if 0x82000000 <= q[i] < 0x84000000 and lo <= q[i + 1] < hi: run.append(q[i + 1] - base)
        else: runs.append(run); run = []
    runs.append(run)
table = max(runs, key=len)
assert len(table) > 1000, 'guest table not found'
game = set()
for h in table:
    k = bisect.bisect_right(starts, h) - 1
    if k >= 0 and h < F[starts[k]][1]: game.add(owner[starts[k]])
other = sorted(set(owner.values()) - game)
with open(sys.argv[2], 'w') as w:
    w.write('address\tsize\n')
    for s in other: w.write(f'{base + s:x}\t{size[s]}\n')
print('table entries', len(table), '| whole functions', len(size), '| game', len(game), size_g := sum(size[s] for s in game), '| other', len(other), sum(size[s] for s in other))
reg = lambda s: 'low <0x140500000' if s < 0x500000 else 'middle' if s < 0x2100000 else 'high >=0x142100000'
print('other by region', dict(collections.Counter(reg(s) for s in other)))
named = {int(l.split('\t')[0], 16) - base for l in open(sys.argv[3]).read().splitlines()[1:]} if len(sys.argv) > 3 else set()
print('string-indexed port functions', len({owner[x] for x in named}), 'of which in game set', len({owner[x] for x in named} & game))
