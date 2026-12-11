"""Write an analysis-only copy of CaesarIV.exe with sane section headers.

The ActiveMARK wrapper left every original section flagged as writable
uninitialised data, so disassemblers treat the game's code as data. This fixes
flags and gives the wrapper's duplicate sections distinct names. Code, data
and the entry point are untouched; the output is never executed.
"""
import struct, sys
src, dst = sys.argv[1], sys.argv[2]
d = bytearray(open(src, 'rb').read())
pe = struct.unpack_from('<I', d, 0x3c)[0]
n, oh = struct.unpack_from('<H', d, pe + 6)[0], struct.unpack_from('<H', d, pe + 20)[0]
CODE, RDATA, DATA = 0x60000020, 0x40000040, 0xC0000040
GAME_ONLY = len(sys.argv) > 3   # mark the wrapper's own code as data, so only the game is lifted
NAMES = [('.text', CODE), ('.rdata', RDATA), ('.data', DATA), ('.tls', DATA), ('.rsrc', RDATA), ('.bss', DATA),
         ('.amtext', CODE), ('.idata', RDATA), ('.amrsrc', RDATA), ('.ampack', RDATA), ('.amidat', RDATA),
         ('.amrsr2', RDATA), ('.amdata', DATA), ('.ambss', RDATA), ('.amrdat', RDATA), ('.amida2', RDATA)]
assert n == len(NAMES)
for i, (name, fl) in enumerate(NAMES):
    q = pe + 24 + oh + 40 * i
    if GAME_ONLY and name == '.amtext': fl = RDATA
    d[q:q + 8] = name.encode().ljust(8, b'\0')
    struct.pack_into('<I', d, q + 36, fl)
open(dst, 'wb').write(d)
