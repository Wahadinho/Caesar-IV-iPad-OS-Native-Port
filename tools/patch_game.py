"""Fixes for bugs in the original game, made in the copy we translate (work/lift/C4l.exe; original/ stays as it is). Run before run_lift.py.
Each one names its address, the bytes it expects and the new ones, and does nothing if it was made already."""
import os
import pefile
R = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); P = f'{R}/work/lift/C4l.exe'
PATCHES = [
    # Letter textures: a page holds n letters, but the loop leaves only once more than n are drawn, so a full page
    # gets one too many and that letter falls off the edge (the "w" of "Start New Game" at 3456x2234). ja -> jae
    (0x641EFF, '0f87b1fdffff', '0f83b1fdffff'),
]
pe = pefile.PE(P, fast_load=True); d = bytearray(open(P, 'rb').read()); n = 0
for va, old, new in PATCHES:
    o = pe.get_offset_from_rva(va - pe.OPTIONAL_HEADER.ImageBase); old, new = bytes.fromhex(old), bytes.fromhex(new); have = bytes(d[o:o + len(old)])
    if have == new: continue
    assert have == old and len(old) == len(new), f'{va:08X}: found {have.hex()}'
    d[o:o + len(new)] = new; n += 1
if n: open(P, 'wb').write(d)
print(n, 'patches made,', len(PATCHES) - n, 'already there')
