"""Index the port's own functions in "Raging Blast 2.exe" by the first-party strings they reference.
Usage: map_port_functions.py <exe> <out.tsv>   Writes addresses and evidence only, no code.
ponytail: RIP-relative LEA scan, so functions that touch no named string are missed; use Ghidra xrefs for those."""
import bisect, collections, re, struct, sys
b = open(sys.argv[1], 'rb').read()
pe = struct.unpack_from('<I', b, 0x3c)[0]
n, opt = struct.unpack_from('<H', b, pe + 6)[0], struct.unpack_from('<H', b, pe + 20)[0]
secs = {}
for i in range(n):
    s = b[pe + 24 + opt + 40 * i:][:40]
    vs, va, rs, rp = struct.unpack_from('<IIII', s, 8)
    secs[s[:8].rstrip(b'\0').decode()] = (va, min(vs, rs), rp)
base = struct.unpack_from('<Q', b, pe + 24 + 24)[0]
va, sz, rp = secs['.pdata']
funcs = sorted(f for f in (struct.unpack_from('<III', b, rp + i) for i in range(0, sz - 11, 12)) if f[0])
starts = [f[0] for f in funcs]
strs = {}
rva, rsz, rrp = secs['.rdata']
for m in re.finditer(rb'[\x20-\x7e]{6,}', b[rrp:rrp + rsz]):
    t = m[0].decode()
    if re.match(r'\[?(rb2::|RB2_|rb2_|\[rb2)', t): strs[rva + m.start()] = t[:140]
hits = collections.defaultdict(set)
tva, tsz, trp = secs['.text']
code = b[trp:trp + tsz]
for m in re.finditer(rb'[\x48\x4c]\x8d[\x05\x0d\x15\x1d\x25\x2d\x35\x3d]', code):
    p = m.start()
    if p + 7 > tsz: continue
    t = tva + p + 7 + struct.unpack_from('<i', code, p + 3)[0]
    if t in strs:
        k = bisect.bisect_right(starts, tva + p) - 1
        if k >= 0 and tva + p < funcs[k][1]: hits[k].add(strs[t])
with open(sys.argv[2], 'w') as w:
    w.write('address\tsize\tevidence\n')
    for k in sorted(hits): w.write(f'{base + funcs[k][0]:x}\t{funcs[k][1] - funcs[k][0]}\t{" | ".join(sorted(hits[k]))}\n')
a = [base + funcs[k][0] for k in hits]
assert a, 'no first-party references found'
print('strings', len(strs), 'functions', len(hits), 'bytes', sum(funcs[k][1] - funcs[k][0] for k in hits), 'range', hex(min(a)), hex(max(a)))
bk = collections.Counter(x >> 20 for x in a)
print('per MiB:', {hex(k << 20): v for k, v in sorted(bk.items())})
