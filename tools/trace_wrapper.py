"""Follow the wrapper-resident functions through their junk jumps.

Static only: decodes from each target, resolving `jmp rel` and `push imm; ret`,
and prints the instructions that actually do something.
"""
import struct, sys
from collections import Counter
from capstone import Cs, CS_ARCH_X86, CS_MODE_32
from capstone.x86 import X86_OP_IMM, X86_OP_MEM
d = open(sys.argv[1], 'rb').read(); B = 0x400000
GL, GH, WL, WH = 0x401000, 0x9959aa, 0xdcd000, 0xf3b60a
md = Cs(CS_ARCH_X86, CS_MODE_32); md.detail = True
rd = lambda va, n: d[va - B:va - B + n]
def trace(entry, limit=4000):
    work, seen, real, junk, bad = [entry], set(), [], 0, []
    ext = Counter()
    while work and len(seen) < limit:
        va = work.pop()
        pend = None
        while va not in seen:
            if not (WL <= va < WH):
                ext[('leaves-to', hex(va))] += 1; break
            i = next(md.disasm(rd(va, 16), va, 1), None)
            if i is None: bad.append(hex(va)); break
            seen.add(va); m = i.mnemonic; op = i.operands
            if m == 'push' and op[0].type == X86_OP_IMM and WL <= (op[0].imm & 0xffffffff) < WH and rd(va + i.size, 1) == b'\xc3':
                junk += 2; va = op[0].imm & 0xffffffff; continue
            # push [static]; ret  and  jmp [static]: a pointer stored in the wrapper's own text
            if op and op[0].type == X86_OP_MEM and not op[0].mem.base and not op[0].mem.index and WL <= (op[0].mem.disp & 0xffffffff) < WH \
               and (m == 'jmp' or (m == 'push' and rd(va + i.size, 1) == b'\xc3')):
                t = struct.unpack('<I', rd(op[0].mem.disp & 0xffffffff, 4))[0]
                if B < t < 0x12fd000: junk += 2; va = t; continue
            if m == 'jmp' and op[0].type == X86_OP_IMM: junk += 1; va = op[0].imm; continue
            if m == 'jmp' and op[0].type == X86_OP_MEM: real.append(i); ext[('jmp-ind', i.op_str)] += 1; break
            if m.startswith('ret'): real.append(i); break
            if m.startswith('j'): real.append(i); work.append(op[0].imm); va += i.size; continue
            if m == 'call':
                real.append(i)
                if op[0].type == X86_OP_IMM:
                    t = op[0].imm; ext[('call-game' if GL <= t < GH else 'call-wrapper', hex(t))] += 1
                else: ext[('api', IAT.get(op[0].mem.disp & 0xffffffff, i.op_str) if op[0].type == X86_OP_MEM else i.op_str)] += 1
                va += i.size; continue
            real.append(i); va += i.size
    return real, junk, bad, ext, bool(work)
def iat():
    out, f = {}, 0xb3cb00
    z = lambda o: d[o:d.index(b'\0', o)].decode()
    while True:
        ilt, _, _, nm, ia = struct.unpack_from('<IIIII', d, f)
        if not nm: return out
        k = 0
        while True:
            v = struct.unpack_from('<I', d, (ilt or ia) + 4 * k)[0]
            if not v: break
            out[B + ia + 4 * k] = z(nm).split('.')[0] + '!' + ('#%d' % (v & 0xffff) if v >> 31 else z(v + 2)); k += 1
        f += 20
IAT = iat()
if __name__ == "__main__":
    import json, re

    tg = json.load(open(sys.argv[2]))
    for t in tg:
        r, j, bad, ext, more = trace(t)
        print(f'{t:#x}: real={len(r)} junk={j} bad={len(bad)}{" TRUNC" if more else ""} {[(k, v) for k, v in ext.most_common(6)]}')
        if len(sys.argv) > 3 and len(r) < int(sys.argv[3]):
            for i in r: print('     ', f'{i.address:#x}', i.mnemonic, i.op_str)
