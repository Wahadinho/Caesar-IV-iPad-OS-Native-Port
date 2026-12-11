"""Every function with a catch block that resumes: entry, try blocks, handlers. Also pulls its lifted C."""
import glob, json, re, struct
from catch_audit import B, d, eh32, ends, read, u
want, info = {}, {}
for va in range(0x996000, 0xb35c9a - 36, 4):
    if u(va) != 0x19930522 or not 0 < u(va + 12) < 200: continue
    nt, tm, L = u(va + 12), u(va + 16), []
    for t in range(nt):
        lo, hi, ch, nc, hs = struct.unpack('<5I', read(tm + 20 * t, 20))
        for k in range(nc):
            adj, ty, disp, h = struct.unpack('<4I', read(hs + 16 * k, 16))
            L.append(dict(lo=lo, hi=hi, ch=ch, ty=ty, adj=adj, disp=struct.unpack('<i', struct.pack('<I', disp))[0], h=h, r=sorted(x for x in ends(h) if isinstance(x, int))))
    if not any(x['r'] for x in L): continue
    stub = d.find(struct.pack('<BI', 0xb8, va), 0x1000, 0x5959aa) + B
    # a /GS function's stub checks the cookie first, so its start is up to 40 bytes before the mov
    i = next((i for k in range(40) for i in [d.find(struct.pack('<BI', 0x68, stub - k), 0x1000, 0x5959aa)] if i > 0 and d[i - 2:i] == b'\x6a\xff'), None)
    if i is None: print('installer not found: FuncInfo', hex(va), 'stub', hex(stub), d[stub - B - 12:stub - B + 10].hex()); continue
    e = next(i - k for k in (5, 9, 10, 12, 2) if d[i - k] == 0x55 or k == 2) + B
    info[e] = L
need = {'sub_%08X' % e for e in info} | {'sub_%08X' % x['h'] for L in info.values() for x in L}
out, cur = {}, None
for f in sorted(glob.glob('work/lift/gen2/recomp_0*.c')):
    for l in open(f):
        if l.startswith('void sub_'):
            n = l[5:17]; cur = n if n in need else None
            if cur: out[cur] = []
        if cur: out[cur].append(l)
        if l.startswith('}'): cur = None
json.dump({'%08X' % e: L for e, L in info.items()}, open('work/host/catchers.json', 'w'), indent=1)
open('work/host/catchers_gen.c', 'w').write(''.join(''.join(v) + '\n' for v in out.values()))
if __name__ == '__main__':
    print(len(info), 'functions', sum(bool(x['r']) for L in info.values() for x in L), 'resuming catches', len(need - set(out)), 'bodies missing')
    for e in info:
        b = ''.join(out.get('sub_%08X' % e, []))
        if 'RECOMP_EH_FRAME' not in b: print('no landing pad', hex(e), d[e - B:e - B + 12].hex())
    t = open('work/host/catchers_gen.c').read(); c = {}
    for m in re.findall(r'\b(RECOMP_\w+)\(', t): c[m] = c.get(m, 0) + 1
    print(c)
