"""Relocated code pointers in a translated DLL that are neither a function nor an address inside one's jump tables: missed_relocs.py <name>..."""
import glob, json, os, re, struct, sys
import pefile
R = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); sys.path.insert(0, f'{R}/third_party/pcrecomp/tools/disasm')
from disasm32 import _TABLE_JMP, table_entries, table_va
from capstone import Cs, CS_ARCH_X86, CS_MODE_32
md = Cs(CS_ARCH_X86, CS_MODE_32)
for n in sys.argv[1:]:
    pe = pefile.PE(f'{R}/work/lift/dll/{n}.dll'); m = bytes(pe.get_memory_mapped_image()); b = pe.OPTIONAL_HEADER.ImageBase; ent = set(json.load(open(f'{R}/work/lift/dll/{n}.entries.json')))
    code = [(b + s.VirtualAddress, b + s.VirtualAddress + s.Misc_VirtualSize) for s in pe.sections if s.Characteristics & 0x20000000]; tx = lambda v: any(x <= v < y for x, y in code)
    arms = {}; read = lambda va, k: m[va - b:va - b + k] if 0 <= va - b < len(m) else None
    for x, y in code:
        i = x - b
        while (i := m.find(b'\xff\x24', i, y - b)) >= 0:
            for q in md.disasm(m[i:i + 8], b + i):
                t = _TABLE_JMP.search(q.op_str)
                if t: arms.update((a, b + i) for a in table_entries(read, table_va(t), tx, 2048))
                break
            i += 1
    miss = {}
    for r in pe.DIRECTORY_ENTRY_BASERELOC:
        for e in r.entries:
            if e.type == 3:
                v = struct.unpack_from('<I', m, e.rva)[0]
                if tx(v) and v not in ent and v not in arms: miss.setdefault(v, []).append(b + e.rva)
    # what the reference looks like: the instruction bytes before it, or a neighbour table
    print(n, len(miss), 'unclaimed')
    for v in sorted(miss)[:int(os.environ.get('N', 40))]:
        a = miss[v][0]; q = next(md.disasm(m[v - b:v - b + 16], v), None)
        print(f'  {v:08X} from {a:08X} {m[a - b - 4:a - b].hex()}  first: {q.mnemonic + " " + q.op_str if q else "?"}')
