"""Take the script state out of saved games: save_script.py <out folder> <save.c4s>... (writes <name>.nrbf)"""
import os, re, struct, sys, zlib
def blocks(d):
    i = 0
    while (i := d.find(b'ZLIB', i)) >= 0:
        try: x = zlib.decompressobj().decompress(d[i + 12:])
        except zlib.error: i += 4; continue
        yield x; i += 12
for f in sys.argv[2:]:
    d = open(f, 'rb').read()
    for x in blocks(d):
        m = re.search(rb'\x00\x01\x00\x00\x00\xff\xff\xff\xff\x01\x00\x00\x00\x00\x00\x00\x00', x)
        if m and m.start() >= 4:
            n = struct.unpack_from('<I', x, m.start() - 4)[0]; p = os.path.join(sys.argv[1], os.path.basename(f)[:-4] + '.nrbf'); open(p, 'wb').write(x[m.start():m.start() + n]); print(p, n, 'bytes, ends with', hex(x[m.start() + n - 1]))
