"""Follow every catch block to all of its ends: rethrow, or return to a resume address."""
import json, struct, sys
sys.path.insert(0, 'third_party/pcrecomp/tools/lift')
import eh32
from capstone import *
from collections import Counter
d = open('original/game/CaesarIV.exe', 'rb').read(); B = 0x400000
md = Cs(CS_ARCH_X86, CS_MODE_32); read = lambda a, n: d[a - B:a - B + n] if 0 <= a - B < len(d) else None
u = lambda v: struct.unpack_from('<I', d, v - B)[0]
THROW = 0x6acc7f; T = (0x401000, 0x9959aa)
def ends(f):
    out, seen, work = set(), set(), [(f, None)]
    while work and len(seen) < 4000:
        a, eax = work.pop()
        while (a, eax) not in seen and T[0] <= a < T[1]:
            seen.add((a, eax)); i = next(md.disasm(read(a, 16), a, 1), None)
            if i is None: out.add('bad'); break
            m, o = i.mnemonic, i.op_str
            if m == 'mov' and o.startswith('eax, 0x'): eax = int(o[5:], 16)
            elif m == 'call':
                if o == hex(THROW): out.add('rethrow/throw'); break
                eax = None
            elif m == 'ret': out.add(eax if eax and T[0] <= eax < T[1] else 'ret?'); break
            elif m == 'int3': out.add('int3'); break
            elif m == 'jmp':
                if not o.startswith('0x'): out.add('jmp?'); break
                a = int(o, 16); continue
            elif m[0] == 'j' and o.startswith('0x'): work.append((int(o, 16), eax))
            elif o.startswith('eax,') and m not in ('cmp', 'test', 'push'): eax = None
            a = i.address + i.size
    return out
res, c = {}, Counter()
if __name__ == "__main__": RUN = True
else: RUN = False
for va in range(0x996000, 0xb35c9a - 36, 4) if RUN else ():
    if u(va) != 0x19930522 or not 0 < u(va + 12) < 200: continue
    try: fl = [f for f in eh32.catch_funclets(read, va) if T[0] <= f < T[1]]
    except Exception: continue
    for f in fl:
        e = ends(f); res[f] = e
        k = 'resumes' if any(isinstance(x, int) for x in e) else 'always rethrows' if e and e <= {'rethrow/throw', 'int3'} else 'other'
        c[k] += 1
        if k == 'other': c['other ' + str(sorted(map(str, e)))] += 1
        simple = eh32.funclet_returns(md, read, f); want = {x for x in e if isinstance(x, int)}
        if want - simple: c['missed by eh32'] += 1; print('missed', hex(f), [hex(x) for x in want - simple])
if RUN: print(len(res), dict(c))
