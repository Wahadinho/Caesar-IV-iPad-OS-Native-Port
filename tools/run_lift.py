"""Lift CaesarIV.exe's own code to C with pcrecomp's drive32."""
import json, os, sys, time
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PC = os.path.join(ROOT, 'third_party', 'pcrecomp', 'tools')
for d in ('lift', 'pe', 'disasm'): sys.path.insert(0, os.path.join(PC, d))
sys.path.insert(0, os.path.join(ROOT, 'tools'))
import drive32, eh_frames
drive32.eh_frame = eh_frames.frame
from drive32 import lift_image
from generate import *            # noqa: F401,F403
img, cat, out = sys.argv[1:4]
t = time.time()
st, entries = lift_image(img, cat, out, split=250)
with open(os.path.join(out, 'recomp_funcs.h'), 'w') as f:
    f.write('#pragma once\n#include <stdint.h>\n' + ''.join(f'void sub_{a:08X}(void);\n' for a in entries))
with open(os.path.join(out, 'recomp_dispatch.c'), 'w') as f:
    f.write('#include "recomp_types.h"\n#include "recomp_funcs.h"\nconst recomp_dispatch_entry_t recomp_dispatch_table[] = {\n' + ''.join(f'    {{ 0x{a:08X}u, sub_{a:08X} }},\n' for a in sorted(entries)) + f'}};\nconst uint32_t recomp_dispatch_count = {len(entries)};\n')
st['seconds'] = round(time.time() - t, 1); st['entries'] = len(entries)
json.dump(st, open(out.rstrip('/') + '_stats.json', 'w'), indent=1)
json.dump(entries, open(out.rstrip('/') + '_entries.json', 'w'))
print(json.dumps(st, indent=1))
