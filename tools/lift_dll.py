"""Translate one of the game's helper DLLs like the game itself: lift_dll.py <dll> <name> <new base> -> work/lift/dll/<name>.

Every code address a DLL stores somewhere has a relocation, so relocations plus exports name nearly every function;
a relocated address only becomes a seed when it is not reached as a jump-table arm (the disassembler decides that).
RELIFT=1 keeps the function list from the last run and only generates the C again.
"""
import glob, json, os, re, struct, subprocess, sys, time
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); PC = os.path.join(ROOT, 'third_party', 'pcrecomp', 'tools')
for d in ('lift', 'pe', 'disasm'): sys.path.insert(0, os.path.join(PC, d))
sys.path.insert(0, os.path.join(ROOT, 'tools'))
import pefile, drive32, eh_frames
drive32.eh_frame = eh_frames.frame
import disasm32; disasm32.table_entries.__defaults__ = (2048,)   # D3DX's parser has jump tables of 297 arms; the tool stops at 256
dll, name, base = sys.argv[1], sys.argv[2], int(sys.argv[3], 16)
out = os.path.join(ROOT, 'work/lift/dll'); os.makedirs(out, exist_ok=True); img = f'{out}/{name}.dll'; cat = f'{out}/{name}.json'; t = time.time()
pe = pefile.PE(dll); d = bytearray(pe.__data__[:]); delta = base - pe.OPTIONAL_HEADER.ImageBase   # pefile's relocate_image also "relocates" the import names
for b in pe.DIRECTORY_ENTRY_BASERELOC:
    for e in b.entries:
        if e.type == 3: o = pe.get_offset_from_rva(e.rva); struct.pack_into('<I', d, o, struct.unpack_from('<I', d, o)[0] + delta & 0xffffffff)
struct.pack_into('<I', d, pe.OPTIONAL_HEADER.get_field_absolute_offset('ImageBase'), base); open(img, 'wb').write(d)
pe = pefile.PE(img); m = pe.get_memory_mapped_image()
code = [(base + s.VirtualAddress, base + s.VirtualAddress + s.Misc_VirtualSize) for s in pe.sections if s.Characteristics & 0x20000000]
intext = lambda v: any(a <= v < b for a, b in code)
seeds = {base + e.address for e in pe.DIRECTORY_ENTRY_EXPORT.symbols if e.address and intext(base + e.address)} | {base + pe.OPTIONAL_HEADER.AddressOfEntryPoint}
exports = {(e.name or b'#%d' % e.ordinal).decode(): base + e.address for e in pe.DIRECTORY_ENTRY_EXPORT.symbols if e.address}
n = len(seeds); rel = set()
every = {base + e.rva for b in pe.DIRECTORY_ENTRY_BASERELOC for e in b.entries if e.type == 3}
table_at = lambda at: at + 4 in every or at - 4 in every      # pointers in a row: a table inside the code, such as Miles' mixers
for b in pe.DIRECTORY_ENTRY_BASERELOC:
    for e in b.entries:
        if e.type != 3: continue
        v = struct.unpack_from('<I', m, e.rva)[0]; at = base + e.rva
        # a pointer held in data, or an immediate `push`/`mov reg|[mem], imm32` in code
        if intext(v) and (not intext(at) or table_at(at) or m[e.rva - 1] == 0x68 or 0xb8 <= m[e.rva - 1] <= 0xbf or m[e.rva - 2] == 0xc7 or m[e.rva - 3] == 0xc7 or m[e.rva - 4] == 0xc7): rel.add(v)
# C++ unwind actions and catch handlers
fi = 0
for rva in range(0, len(m) - 36):
    if m[rva + 1:rva + 4] != b'\x05\x93\x19' or m[rva] not in (0x20, 0x21, 0x22): continue
    ms, um, nt, tb = struct.unpack_from('<4I', m, rva + 4); ok = lambda v, z: 0 <= v - base <= len(m) - z
    if ms > 5000 or nt > 500 or ms and not ok(um, 8 * ms) or nt and not ok(tb, 20 * nt): continue
    fi += 1; rel |= {v for k in range(ms) if intext(v := struct.unpack_from('<I', m, um - base + 8 * k + 4)[0])}
    for k in range(nt):
        nc, h = struct.unpack_from('<2I', m, tb - base + 20 * k + 12)
        rel |= {v for q in range(nc) if ok(h, 16 * nc) and intext(v := struct.unpack_from('<I', m, h - base + 16 * q + 12)[0])}
# the arms of `jmp [reg*4 + table]` are not functions
arms = set()
from disasm32 import _TABLE_JMP, table_entries, table_va
from capstone import Cs, CS_ARCH_X86, CS_MODE_32
md = Cs(CS_ARCH_X86, CS_MODE_32); read = lambda va, k: m[va - base:va - base + k] if 0 <= va - base < len(m) else None
for a, b in code:
    i = a - base
    while (i := m.find(b'\xff\x24', i, b - base)) >= 0:
        for q in md.disasm(m[i:i + 8], base + i):
            x = _TABLE_JMP.search(q.op_str)
            if x: arms |= set(table_entries(read, table_va(x), intext))
            break
        i += 1
new = sorted(seeds | rel - arms)
if os.environ.get('SEEDS_ONLY'): old = set(json.load(open(f'{out}/{name}.seeds.json'))); ent = set(json.load(open(f'{out}/{name}.entries.json'))); print(name, 'new seeds', len(set(new) - old), 'without a function', [hex(v) for v in new if v not in ent][:30]); sys.exit()
json.dump(new, open(f'{out}/{name}.seeds.json', 'w')); json.dump(exports, open(f'{out}/{name}.exports.json', 'w'))
print(name, 'exports', n, 'relocated code pointers', len(rel), 'table arms left out', len(rel & arms), 'funcinfo', fi, flush=True)
if not os.environ.get('RELIFT'): subprocess.run([sys.executable, '-c', f'import sys; sys.path[:0]=["{PC}/disasm","{PC}/pe"]; import disasm32; disasm32.table_entries.__defaults__ = (2048,); sys.exit(disasm32.main(sys.argv[1:]))', img, '--seed-functions', f'{out}/{name}.seeds.json', '-o', cat], check=True, stdout=open(f'{out}/{name}.log', 'w'), stderr=subprocess.STDOUT)
st, entries = drive32.lift_image(img, cat, f'{out}/{name}', split=250)
open(f'{out}/{name}/recomp_funcs.h', 'w').write('#pragma once\n#include <stdint.h>\n' + ''.join(f'void sub_{a:08X}(void);\n' for a in entries))
json.dump(sorted(entries), open(f'{out}/{name}.entries.json', 'w')); st['seconds'] = round(time.time() - t, 1); st['entries'] = len(entries)
json.dump(st, open(f'{out}/{name}.stats.json', 'w'), indent=1); print(json.dumps(st), flush=True)

# two instructions pcrecomp's lifter leaves out, in D3DX's SSE code for half floats (D3DXFloat32To16Array). The 3DNow! code stays as it is: we never report 3DNow!
def fill_in(folder):
    reg = r'(?:[^;*]*?)\*/ /\* (0x[0-9A-F]+): '; n = 0
    for f in sorted(glob.glob(f'{folder}/recomp_0*.c')):
        s = t = open(f).read()
        t = re.sub(r'; /\* UNIMPLEMENTED: packssdw' + reg + r'packssdw xmm(\d), xmm(\d) \*/', lambda m: f'{{ xmm_t _a = _xmm[{m[2]}], _b = _xmm[{m[3]}]; for (int _k = 0; _k < 4; _k++) _xmm[{m[2]}].i16[_k] = mmx_sat16((int32_t)_a.u32[_k]), _xmm[{m[2]}].i16[_k + 4] = mmx_sat16((int32_t)_b.u32[_k]); }} /* {m[1]}: packssdw xmm{m[2]}, xmm{m[3]} */', t)
        t = re.sub(r'; /\* UNIMPLEMENTED: pmaxsw' + reg + r'pmaxsw mm(\d), qword ptr \[(0x[0-9a-f]+)\] \*/', lambda m: f'{{ uint64_t _b = MEM64({m[3]}), _r = 0; for (int _k = 0; _k < 4; _k++) {{ int16_t _x = MM_W(_mm[{m[2]}], _k), _y = MM_W(_b, _k); _r |= MM_PUT_W(_k, _x > _y ? _x : _y); }} _mm[{m[2]}] = _r; }} /* {m[1]}: pmaxsw mm{m[2]}, qword ptr [{m[3]}] */', t)
        if t != s: open(f, 'w').write(t); n += sum(a != b for a, b in zip(s.split('\n'), t.split('\n')))
    return n
print('filled in', fill_in(f'{out}/{name}'), 'instructions')
