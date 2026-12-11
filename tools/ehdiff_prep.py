"""Prepare the exception differential test: which code is a function's own, how stubs return, and its lifted C."""
import csv, glob, json, re, struct
from capstone import *
import sys; sys.path.insert(0, 'third_party/pcrecomp/tools/lift'); sys.path.insert(0, 'tools')
import eh32, eh_frames
from catch_audit import ends
d = open('original/game/CaesarIV.exe', 'rb').read(); B = 0x400000; T = (0x401000, 0x9959aa)
md = Cs(CS_ARCH_X86, CS_MODE_32); u = lambda v: struct.unpack_from('<I', d, v - B)[0]; read = lambda a, n: d[a - B:a - B + n] if 0 <= a - B < len(d) else None
G = set()
for r in csv.DictReader(open('work/ghidra/functions.tsv'), delimiter='\t'):
    try: G.add(int(r['entry'], 16))
    except ValueError: pass
CAT = {f['address']: f for f in json.load(open('work/lift/functions.json'))['functions']}
REAL = {0x6acc7f, 0x6afb9b, 0x6afbce, 0x6b2a3c, 0x6b2a81}   # throw, __EH_prolog3 pair, __SEH_prolog4/epilog4
for a in G:     # helpers that move the caller's stack: __EH_epilog3, _chkstk
    if 0x6a7000 < a < 0x6d4000 and (read(a, 11) == bytes.fromhex('8b4df464890d00000000' '59') or read(a, 7) == bytes.fromhex('518d4c24042bc8') or read(a, 8) == bytes.fromhex('518d4c24082bc883') or read(a, 5) == bytes.fromhex('3d00100000')): REAL.add(a)
def walk(roots):
    own, calls, work = {}, {}, list(roots)
    while work:
        a = work.pop()
        while a not in own and T[0] <= a < T[1]:
            i = next(md.disasm(read(a, 16), a, 1), None)
            if i is None: break
            own[a] = i; m, o = i.mnemonic, i.op_str
            if m == 'call': calls[a] = int(o, 16) if o.startswith('0x') else None
            if m in ('ret', 'int3'): break
            if m == 'call' and o == '0x6acc7f': break
            if m[0] == 'j' and o.startswith('0x'):
                t = int(o, 16)
                if not (m == 'jmp' and t in G and t not in roots): work.append(t)
            if m == 'jmp':
                q = re.search(r'\[e..\*4 \+ (0x\w+)\]', o)
                if q:
                    k = int(q[1], 16)
                    while T[0] <= u(k) < T[1] and abs(u(k) - a) < 0x8000: work.append(u(k)); k += 4
                break
            a += i.size
    return own, calls
def retn(a, depth=0):
    """Bytes a callee pops: the largest of its returns (a noreturn path may show none, or a shared tail's)."""
    own, _ = walk([a]); n = [int(i.op_str, 16) if i.op_str else 0 for i in own.values() if i.mnemonic == 'ret']
    if n: return max(n)
    for i in own.values():
        if i.mnemonic == 'jmp' and i.op_str.startswith('0x') and int(i.op_str, 16) in G and depth < 4: return retn(int(i.op_str, 16), depth + 1)
    # no return at all and a throw inside: it never comes back, so both halves always throw from it
    return 0x10000 if any(i.mnemonic == 'call' and i.op_str == '0x6acc7f' for i in own.values()) else 0
F = {}
for a in sorted(CAT):
    if a not in G and CAT[a]['entry_kind'] != 'start': continue
    L = list(md.disasm(read(a, 64), a))[:12]; r = eh_frames.frame(md, read, L)
    if not r or not r[0]: continue
    fi = None
    for i in md.disasm(read(a, 160), a):
        for q in re.findall(r'0x[0-9a-f]{6}', i.op_str) if i.mnemonic in ('push', 'mov') else ():
            fi = fi or eh32.funcinfo(read, int(q, 16)) if T[0] <= int(q, 16) < T[1] else fi
        if fi: break
    if not fi: print('SEH only, skipped', hex(a)); continue
    tries, unw = [], [u(u(fi + 8) + 8 * k + 4) for k in range(u(fi + 4))]
    for t in range(u(fi + 12)):
        lo, hi, ch, nc, hs = struct.unpack('<5I', read(u(fi + 16) + 20 * t, 20))
        for k in range(nc):
            adj, ty, disp, h = struct.unpack('<4I', read(hs + 16 * k, 16)); tries.append(dict(lo=lo, hi=hi, ty=ty, h=h, resumes=any(isinstance(x, int) for x in ends(h))))
    roots = {a} | {x['h'] for x in tries} | {x for x in unw if x} | set(r[0])
    own, calls = walk(roots); F[a] = dict(tries=tries, own=own, calls=calls, roots=roots)
print(len(F), 'functions', sum(len(f['tries']) for f in F.values()), 'catch blocks,', sum(t['resumes'] for f in F.values() for t in f['tries']), 'resuming')
sites, callee = {}, {}
HOOK = {0xe73c7c: 4, 0xe4e237: 20, 0xe67cf4: 20, 0xe73c22: 4, 0xe45087: 4, 0xe6d56a: 16, 0xe73b02: 20, 0xe45840: 4, 0xe63720: 28, 0xe73127: 8}
for f in F.values():
    for a, t in f['calls'].items():
        i = f['own'][a]
        if t in HOOK: sites[a] = HOOK[t]
        elif t is not None: callee[t] = retn(t)
        else:
            n = f['own'].get(a + i.size); pops = 0
            if not (n and n.mnemonic == 'add' and n.op_str.startswith('esp')):
                prev = sorted(x for x in f['own'] if a - 60 < x < a)
                for x in reversed(prev):
                    m = f['own'][x].mnemonic
                    if m == 'push': pops += 4
                    elif m in ('call', 'ret') or m[0] == 'j': break
            sites[a] = pops
    for a, i in f['own'].items():
        if i.mnemonic == 'jmp' and i.op_str.startswith('0x') and int(i.op_str, 16) not in f['own']: callee[int(i.op_str, 16)] = retn(int(i.op_str, 16))
# ---- lifted C: own code renamed t_, everything it calls renamed stub_
need = {}
for a, f in F.items():
    for x in f['own']:
        if x in CAT: need.setdefault('sub_%08X' % x, []).append(a)
body, cur = {}, None
for g in sorted(glob.glob('work/lift/gen2/recomp_0*.c')):
    for l in open(g):
        if l.startswith('void sub_'):
            cur = l[5:17] if l[5:17] in need else None
            if cur: body[cur] = []
        if cur: body[cur].append(l)
        if l.startswith('}'): cur = None
out, stubs, table, missing = [], set(), [], [n for n in need if n not in body]
for n, fs in need.items():
    if n not in body: continue
    TAIL = '{ RECOMP_FLAGS_OUT(); RECOMP_REGS_OUT(); %s(); RECOMP_REGS_IN(); }'     # what RECOMP_ITAIL does around its jump
    for a in fs:
        own = F[a]['own']
        def ren(m):
            v = int(m[1], 16)
            if v in own or v == a: return 't%X_%08X' % (a, v) if 'sub_%08X' % v in body else 'stub_%08X' % v
            if v in REAL: return m[0]
            stubs.add(v); callee.setdefault(v, retn(v)); return 'stub_%08X' % v
        t = re.sub(r'\bsub_([0-9A-F]{8})\b', ren, ''.join(body[n]))
        t = re.sub(r'(RECOMP_ICALL\w*\([^\n]*/\* 0x([0-9A-F]{8}): call)', r'g_site = 0x\2u; \1', t)
        def tail(m):     # `jmp destructor` out of an unwind step
            v = int(m[1], 16)
            if v in own: return TAIL % ('t%X_%08X' % (a, v))
            stubs.add(v); callee.setdefault(v, retn(v)); return TAIL % ('stub_%08X' % v)
        t = re.sub(r'RECOMP_ITAIL\(0x([0-9A-F]{8})u\)', tail, t)
        out.append(t); table.append((a, int(n[4:], 16)))
with open('work/host/ehdiff_gen.c', 'w') as f:
    f.write('#define RECOMP_GENERATED_CODE\n#include "recomp_types.h"\n#include "recomp_funcs.h"\n#include <math.h>\n#include <string.h>\nextern uint32_t g_site; void stub(uint32_t va, uint32_t pops);\n')
    f.write(''.join('void stub_%08X(void) { stub(0x%Xu, %d); }\n' % (v, v, callee[v]) for v in sorted(stubs)))
    f.write(''.join('void t%X_%08X(void);\n' % x for x in table) + '\n'.join(out))
    f.write('const struct { uint32_t f, va; recomp_func_t fn; } ehdiff_table[] = {\n' + ''.join('{0x%X, 0x%X, t%X_%08X},\n' % (a, v, a, v) for a, v in table) + '{0}};\n')
    f.write('const uint32_t ehdiff_sites[][2] = {\n' + ''.join('{0x%X, %d},\n' % x for x in sorted(sites.items())) + '{0}};\n')
# what the runtime itself calls on an exception object: its destructor (no arguments) and copy constructors
objs, i = {}, 0x1000
while (i := d.find(b'\xe8', i + 1, 0x5959aa)) > 0:
    if i + B + 5 + struct.unpack_from('<i', d, i + 1)[0] != 0x6acc7f: continue
    for j in range(i - 24, i - 4):
        ti = u(j + 1 + B)
        if d[j] == 0x68 and 0x996000 <= ti < 0xb35c00 and 0x996000 <= u(ti + 12) < 0xb35c00 and 0 < u(u(ti + 12)) < 20:
            if u(ti + 4): objs[u(ti + 4)] = 0
            for q in range(u(u(ti + 12))):
                ct = u(u(ti + 12) + 4 + 4 * q)
                if u(ct + 24): objs[u(ct + 24)] = retn(u(ct + 24))
print(len(objs), 'exception destructors and copy constructors')
open('work/host/ehdiff_objs.inc', 'w').write(''.join('{0x%X, %d},\n' % x for x in sorted(objs.items())))
cases = [(a, k) for a, f in F.items() for k in range(len(f['tries']))]
with open('work/host/ehdiff_cases.inc', 'w') as f:
    for a, k in cases: t = F[a]['tries'][k]; f.write('{0x%X, %d, 0x%X, 0x%X, %d},\n' % (a, t['lo'], t['hi'], t['ty'], t['resumes']))
json.dump(dict(cases=[[a, F[a]['tries'][k]['lo'], F[a]['tries'][k]['hi'], F[a]['tries'][k]['ty'], F[a]['tries'][k]['resumes']] for a, k in cases], own={a: sorted([x, i.size] for x, i in f['own'].items()) for a, f in F.items()},
               objs=objs, handlers={a: [t['h'] for t in f['tries']] for a, f in F.items()}, callee=callee, sites=sites, real=sorted(REAL)), open('work/host/ehdiff.json', 'w'))
print(len(stubs), 'direct callees stubbed;', len(sites), 'indirect sites;', len(missing), 'own bodies missing', missing[:5], 'real helpers', [hex(x) for x in sorted(REAL)])
