"""Add functions the analysis missed to work/lift/functions.json: add_function.py <hex>...  Each is followed from its start;
false starts the analyser had put inside its instructions are dropped, real ones inside its body become aliases."""
import json, os, sys
R = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); sys.path.insert(0, f'{R}/third_party/pcrecomp/tools/disasm')
from disasm32 import _TABLE_JMP, table_entries, table_va
from capstone import Cs, CS_ARCH_X86, CS_MODE_32
p = f'{R}/work/lift/functions.json'; d = open(f'{R}/work/lift/C4l.exe', 'rb').read(); cat = json.load(open(p)); F = {f['address']: f for f in cat['functions']}
md = Cs(CS_ARCH_X86, CS_MODE_32); ok = lambda v: 0x401000 <= v < 0x991000; read = lambda v, n: d[v - 0x400000:v - 0x400000 + n]
for a in (int(x, 16) for x in sys.argv[1:]):
    seen, todo, calls = {}, [a], set()
    while todo:
        v = todo.pop()
        while v not in seen:
            q = next(md.disasm(read(v, 16), v), None)
            if not q: break
            seen[v] = q.size; m = q.mnemonic; t = int(q.op_str, 16) if q.op_str.startswith('0x') else None
            if m == 'call' and t: calls.add(t)
            if m == 'jmp':
                x = _TABLE_JMP.search(q.op_str)
                if x: todo += table_entries(read, table_va(x), ok)
                elif t: todo.append(t)
                break
            if m[0] == 'j' and t: todo.append(t)
            if m in ('ret', 'int3'): break
            v += q.size
    # the body is the run of code connected to the start; a far jump (a shared tail) belongs to another function
    end = a; 
    for v in sorted(seen):
        if v > end + 64: break
        end = max(end, v + seen[v])
    inside = {v + k for v, n in seen.items() if a <= v < end for k in range(1, n)}
    drop = [v for v in F if v in inside]; alias = [v for v in F if a < v < end and v in seen and F[v]['entry_kind'] == 'start']
    for v in drop: del F[v]
    for v in alias: F[v]['entry_kind'] = 'alias'; F[v]['end'] = end; F[v]['size'] = end - v
    for f in F.values():
        if f['address'] < a < f['end']: f['end'] = a; f['size'] = a - f['address']
    F[a] = {'address': a, 'address_hex': f'0x{a:08X}', 'name': f'sub_{a:08X}', 'end': end, 'size': end - a, 'num_blocks': 1, 'num_instructions': len(seen), 'is_thunk': False, 'entry_kind': 'start', 'calls_to': sorted(calls)}
    print(f'{a:06X}-{end:06X}: {len(seen)} instructions; dropped', [hex(v) for v in drop], 'now aliases', [hex(v) for v in alias])
cat['functions'] = [F[a] for a in sorted(F)]; json.dump(cat, open(p, 'w'), indent=1)
