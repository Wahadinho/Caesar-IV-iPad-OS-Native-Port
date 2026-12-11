"""Seed every C++ exception funclet: FuncInfo -> unwind actions and catch handlers, plus the handler stubs."""
import json, struct, sys
from collections import Counter
d = open(sys.argv[1], 'rb').read(); B = 0x400000
TL, TH, RL, RH = 0x401000, 0x9959aa, 0x996000, 0xb35c9a
u = lambda va: struct.unpack_from('<I', d, va - B)[0]
intext = lambda v: TL <= v < TH
seeds, c, tries = set(), Counter(), 0
fi_at = {}
for va in range(RL, RH - 36, 4):
    if u(va) not in (0x19930520, 0x19930521, 0x19930522): continue
    ms, um, nt, tb = struct.unpack_from('<4I', d, va - B + 4)
    if ms > 5000 or not (RL <= um < RH or ms == 0): continue
    if nt and not (RL <= tb < RH and nt < 500): c['rejected'] += 1; continue
    if nt and any(not RL <= struct.unpack_from('<5I', d, tb - B + 20 * t)[4] < RH or struct.unpack_from('<5I', d, tb - B + 20 * t)[3] > 64 for t in range(nt)): c['rejected'] += 1; continue
    fi_at[va] = (ms, nt); c['funcinfo'] += 1; c['with try blocks'] += nt > 0
    for k in range(ms):
        a = u(um + 8 * k + 4)
        if intext(a): seeds.add(a); c['unwind actions'] += 1
    for t in range(nt):
        _, _, _, nc, h = struct.unpack_from('<5I', d, tb - B + 20 * t); c['try blocks'] += 1
        for k in range(nc):
            a = u(h + 16 * k + 12)
            if intext(a): seeds.add(a); c['catch handlers'] += 1
# handler stubs: mov eax, FuncInfo; jmp __CxxFrameHandler
i = TL - B
while True:
    i = d.find(b'\xb8', i, TH - B)
    if i < 0: break
    if u(i + 1 + B) in fi_at and d[i + 5] == 0xe9: c['stubs'] += 1; c[('target', hex(i + 10 + struct.unpack_from('<i', d, i + 6)[0] + B))] += 1
    i += 1
print(dict(c)); s = set(json.load(open(sys.argv[2]))); print('old', len(s), 'new', len(seeds - s)); json.dump(sorted(s | seeds), open(sys.argv[3], 'w'))
