"""One dispatch table over the game and the translated DLLs, plus what the loader needs to know about each DLL.
link_tables.py <out.c> <name>... (DLLs under work/lift/dll); the game itself is work/lift/gen2."""
import json, os, re, sys
R = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
out, names = sys.argv[1], sys.argv[2:]
ent = {int(a, 16) for a in re.findall(r'\{ 0x([0-9A-F]{8})u, sub_', open(f'{R}/work/lift/gen2/recomp_dispatch.c').read())}
mods = []
for n in names:
    e = json.load(open(f'{R}/work/lift/dll/{n}.entries.json')); assert not ent & set(e); ent |= set(e)
    mods.append((n, json.load(open(f'{R}/work/lift/dll/{n}.exports.json'))))
with open(out, 'w') as f:
    f.write('#include "recomp_types.h"\n#include "port.h"\n' + ''.join(f'void sub_{a:08X}(void);\n' for a in sorted(ent)))
    f.write('const recomp_dispatch_entry_t recomp_dispatch_table[] = {\n' + ''.join(f'{{0x{a:08X}u, sub_{a:08X}}},\n' for a in sorted(ent)) + f'}};\nconst uint32_t recomp_dispatch_count = {len(ent)};\n')
    for n, x in mods: f.write(f'static const port_export_t x_{n}[] = {{\n' + ''.join(f'{{"{k}", 0x{v:08X}u}},\n' for k, v in sorted(x.items())) + '{0, 0}};\n')
    f.write('const port_dll_t port_dlls[] = {\n' + ''.join(f'{{"{n}", "work/lift/dll/{n}.dll", x_{n}}},\n' for n, _ in mods) + '{0, 0, 0}};\n')
print(len(ent), 'functions,', len(mods), 'DLLs')
