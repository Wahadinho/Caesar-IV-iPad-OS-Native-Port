"""Pull every distinct vertex/pixel shader out of the compiled effects."""
import glob, hashlib, os, struct, sys
from collections import Counter
src, out = sys.argv[1:3]; seen, c = {}, Counter()
for f in glob.glob(src + '/*.fxo'):
    d = open(f, 'rb').read(); w = struct.unpack('<%dI' % (len(d) // 4), d[:len(d) // 4 * 4]); i = 0
    while i < len(w):
        v = w[i]
        if v >> 16 in (0xfffe, 0xffff) and (v >> 8 & 255) in (1, 2, 3) and (v & 255) <= 4:
            major, j = v >> 8 & 255, i + 1
            while j < len(w) and w[j] != 0xffff:
                t = w[j]
                if t & 0xffff == 0xfffe: j += 1 + (t >> 16 & 0x7fff); continue   # comment block (CTAB)
                j += 1
                if major >= 2: j += t >> 24 & 15                                 # instruction length
                else:
                    while j < len(w) and w[j] >> 31 and t & 0xffff != 81: j += 1 # SM1: operands have bit 31 set
                    if t & 0xffff == 81: j += 5                                  # def: register + 4 floats
            if j < len(w) and j > i + 2:
                b = struct.pack('<%dI' % (j + 1 - i), *w[i:j + 1]); h = hashlib.sha1(b).hexdigest()[:12]
                kind = ('vs' if v >> 16 == 0xfffe else 'ps') + '_%d_%d' % (major, v & 255); c['refs ' + kind] += 1
                if h not in seen: seen[h] = kind; c[kind] += 1; open(f'{out}/{kind}_{h}.dxso', 'wb').write(b)
                i = j
        i += 1
print(len(seen), 'distinct shaders', dict(sorted(c.items())))
