"""Find a game class by a part of its name and list its virtual functions: vtable.py <name>
Each line: slot, function, bytes of arguments it removes (ret N), and the strings it mentions."""
import os, re, struct, subprocess, sys
R = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); d = open(f'{R}/work/lift/C4l.exe', 'rb').read(); B = 0x400000
u = lambda a: struct.unpack_from('<I', d, a - B)[0]
def refs(v, lo=0x991000, hi=0xB90000):
    k = struct.pack('<I', v); i = lo - B
    while 0 <= (i := d.find(k, i, hi - B)): yield i + B; i += 4
def text(a):
    b = d[a - B:a - B + 200]; w = re.match(rb'(?:[\x20-\x7e]\x00){4,}', b); s = re.match(rb'[\x20-\x7e]{4,}', b); return w[0].decode('utf-16le') if w else s[0].decode() if s else None
for m in re.finditer(rb'\.\?A[VU][\x21-\x7e]*' + sys.argv[1].encode() + rb'[\x21-\x7e]*\x00', d):
    td = m.start() + B - 8; print(m[0][:-1].decode(), f'type descriptor {td:08X}')
    for c in refs(td):
        col = c - 12
        if u(col) != 0: continue
        for v in refs(col):
            t = v + 4; n = 0; print(f'  vtable {t:08X}, offset {u(col + 4)}')
            while 0x401000 <= (f := u(t + 4 * n)) < 0x991000 and (n == 0 or next(refs(t + 4 * n), None) is None):
                a = subprocess.run([f'{R}/tools/asm.sh', f'{f:08X}', '1,4000'], capture_output=True, text=True).stdout; r = re.findall(r' ret ?(\w*)', a)
                s = [x for x in (text(int(h, 16)) for h in re.findall(r'push 0x(9[9a-f]\w{4}|a\w{5}|b\w{5})\b', a) if B < int(h, 16) < 0xB90000) if x]
                print(f'    {n:3} {f:08X} ret {r[-1] if r else "?":5} {len(a.splitlines()):4} lines  {s[:4]}'); n += 1
