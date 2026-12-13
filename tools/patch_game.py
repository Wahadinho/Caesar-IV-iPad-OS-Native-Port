"""Fixes for bugs in the original game, made in the copy we translate (work/lift/C4l.exe; original/ stays as it is). Run before run_lift.py.
Each one names its address, the bytes it expects and the new ones, and does nothing if it was made already."""
import os
import pefile
R = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); P = f'{R}/work/lift/C4l.exe'
PATCHES = [
    # Letter textures: a page holds n letters, but the loop leaves only once more than n are drawn, so a full page
    # gets one too many and that letter falls off the edge (the "w" of "Start New Game" at 3456x2234). ja -> jae
    (0x641EFF, '0f87b1fdffff', '0f83b1fdffff'),
    # Speed, the same result: an effect's technique lookup by key (0x5C55E0) keeps found techniques in a map, but not a
    # failed search (-1), so an effect without the first technique asked for searches all its techniques again in every
    # run of the draw list: 2.5% of a paused Roma et Nero frame. Keep -1 too. Each key goes with a fixed requirement list
    # (members of the technique and shadow managers; the other list is a fixed empty one), so a search that failed would
    # fail again. je -> nop nop
    (0x5C562D, '740f', '9090'),
]
pe = pefile.PE(P, fast_load=True); d = bytearray(open(P, 'rb').read()); n = 0
for va, old, new in PATCHES:
    o = pe.get_offset_from_rva(va - pe.OPTIONAL_HEADER.ImageBase); old, new = bytes.fromhex(old), bytes.fromhex(new); have = bytes(d[o:o + len(old)])
    if have == new: continue
    assert have == old and len(old) == len(new), f'{va:08X}: found {have.hex()}'
    d[o:o + len(new)] = new; n += 1
if n: open(P, 'wb').write(d)
print(n, 'patches made,', len(PATCHES) - n, 'already there')
