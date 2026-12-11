"""Code addresses that the game's instructions store or push, but that have no translated function: callbacks the analysis missed.
Prints one address a line with where it is used; with --seeds writes work/lift/seeds_callbacks.json."""
import glob, json, os, re, struct, sys
from capstone import Cs, CS_ARCH_X86, CS_MODE_32
R = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); d = open(f'{R}/work/lift/C4l.exe', 'rb').read(); CODE = (0x401000, 0x991000)
ent = {int(a, 16) for a in re.findall(r'\{ 0x([0-9A-F]{8})u, sub_', open(f'{R}/work/lift/gen2/recomp_dispatch.c').read())}
starts, use = set(), {}
pat = re.compile(r'/\* 0x([0-9A-F]{8}): (\S+) (.*?) \*/')
for f in glob.glob(f'{R}/work/lift/gen2/recomp_0*.c'):
    for l in open(f):
        m = pat.search(l)
        if not m: continue
        at = int(m[1], 16); starts.add(at)
        if m[2] not in ('mov', 'push', 'lea', 'cmp'): continue
        for x in re.findall(r'(?:^|, )0x([0-9a-f]{6})$', m[3]):
            v = int(x, 16)
            if CODE[0] <= v < CODE[1] and v not in ent: use.setdefault(v, set()).add(at)
md = Cs(CS_ARCH_X86, CS_MODE_32)
def score(v):                                        # does it decode as a function: instructions up to a return or jump, no rubbish
    n = 0
    for q in md.disasm(d[v - 0x400000:v - 0x400000 + 4000], v):
        if q.mnemonic in ('arpl', 'insb', 'insd', 'outsb', 'outsd', 'bound', 'hlt', 'in', 'out', 'into', 'iretd', 'salc', 'aaa', 'aas', 'daa', 'das', 'int3', 'popal', 'pushal', 'les', 'lds', 'lcall', 'ljmp', 'retf') or q.bytes[:2] == b'\0\0': return 0
        n += 1
        if q.mnemonic in ('ret', 'jmp') or n > 60: return n
    return 0
good = []
for v in sorted(use):
    s = score(v); print(f'{v:06X} {"function" if s else "data    "} {s:3d} instructions, {"inside translated code" if v in starts else "untranslated":22s} used at', ' '.join(f'{a:06X}' for a in sorted(use[v])[:4]), d[v - 0x400000:v - 0x400000 + 10].hex())
    if s: good.append(v)
print(len(use), 'addresses,', len(good), 'look like functions', file=sys.stderr)
if '--seeds' in sys.argv: json.dump(good, open(f'{R}/work/lift/seeds_callbacks.json', 'w'))
