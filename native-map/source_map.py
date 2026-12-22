"""Tie native functions to their original source file, line and name.
Usage: source_map.py <exe> <out.tsv>   Metadata only, no code.
The compiler builds source_location on the stack, so this pairs each LEA of a source path with the
nearest function-name LEA and small immediate store around it.
ponytail: line and name are nearest-neighbour guesses; file attribution is exact. Functions that never log are missed."""
import bisect, collections, re, struct, sys
b = open(sys.argv[1], 'rb').read()
pe = struct.unpack_from('<I', b, 0x3c)[0]
n, opt = struct.unpack_from('<H', b, pe + 6)[0], struct.unpack_from('<H', b, pe + 20)[0]
base = struct.unpack_from('<Q', b, pe + 48)[0]
secs = {}
for i in range(n):
    s = b[pe + 24 + opt + 40 * i:][:40]
    vs, va, rs, rp = struct.unpack_from('<IIII', s, 8)
    secs[s[:8].rstrip(b'\0').decode()] = (va, min(vs, rs), rp)
paths, names = {}, {}
for sec in ('.rdata', '.data'):
    va, sz, rp = secs[sec]
    for m in re.finditer(rb'[\x20-\x7e]{6,1500}(?=\0)', b[rp:rp + sz]):
        t = m[0].decode()
        if re.search(r'[\\/]\w+\.(cpp|h|cc|hpp|inl)$', t):
            t = re.sub(r'^.*?(rb2-source|rexglue-rb2|rexglue-sdk-v2)/', r'\1/', t.replace('\\', '/'))
            paths[va + m.start()] = t
        elif re.match(r'[\w:<>~`\' ,*&()\[\]]*\w+(::|\()', t) or re.fullmatch(r'[A-Za-z_]\w+', t):
            names[va + m.start()] = t[:200]
assert paths, 'no source paths'
va, sz, rp = secs['.pdata']
F = sorted(f for f in (struct.unpack_from('<III', b, rp + i) for i in range(0, sz - 11, 12)) if f[0])
st = [f[0] for f in F]
tva, tsz, trp = secs['.text']
code = b[trp:trp + tsz]
lea = []
for m in re.finditer(rb'(?=[\x48\x4c]\x8d[\x05\x0d\x15\x1d\x25\x2d\x35\x3d])', code):
    p = m.start()
    if p + 7 <= tsz:
        t = tva + p + 7 + struct.unpack_from('<i', code, p + 3)[0]
        if t in paths or t in names: lea.append((p, t))
rows = collections.defaultdict(set)
for i, (p, t) in enumerate(lea):
    if t not in paths: continue
    k = bisect.bisect_right(st, tva + p) - 1
    if k < 0 or tva + p >= F[k][1]: continue
    near = [(abs(q - p), names[u]) for q, u in lea[max(0, i - 4):i + 5] if u in names and abs(q - p) < 64 and ('::' in names[u] or '(' in names[u])]
    w = code[max(0, p - 48):p + 48]
    lines = [struct.unpack_from('<I', w, m.end())[0] for m in re.finditer(rb'\xc7(?:\x44\x24.|\x45.|\x84\x24....|\x85....)', w, re.S) if m.end() + 4 <= len(w)]
    lines = [x for x in lines if 8 < x < 200000]
    rows[k].add((paths[t], max(lines, default=0), min(near)[1] if near else ''))
with open(sys.argv[2], 'w') as w:
    w.write('address\tsize\tfile\tline\tfunction\n')
    for k in sorted(rows):
        for f, l, g in sorted(rows[k]): w.write(f'{base + F[k][0]:x}\t{F[k][1] - F[k][0]}\t{f}\t{l or ""}\t{g}\n')
port = {k for k in rows if any(r[0].startswith('rb2-source/src') for r in rows[k])}
print('paths', len(paths), '| functions tied to a file', len(rows), '| port functions', len(port), 'bytes', sum(F[k][1] - F[k][0] for k in port))
c = collections.defaultdict(lambda: [set(), set(), 0, []])
for k in port:
    for f, l, g in rows[k]:
        if f.startswith('rb2-source/src'): c[f][0].add(k); c[f][1].add(g); c[f][2] = max(c[f][2], l); c[f][3].append(F[k][0])
for f, (ks, g, l, a) in sorted(c.items(), key=lambda x: min(x[1][3])): print(f'{base + min(a):x}-{base + max(a):x} funcs {len(ks):3} names {len(g - {""}):3} maxline {l:6} {f[11:]}')
