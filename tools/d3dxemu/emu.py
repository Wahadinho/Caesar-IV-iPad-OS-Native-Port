"""Run d3dx9_29's effect compiler under Unicorn. No Windows, no Rosetta."""
import math, os, re, struct, sys
import pefile
from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_INTR, UC_HOOK_MEM_UNMAPPED, UcError
from unicorn.x86_const import *
W = sys.argv[1] if __name__ == '__main__' else 'work/shaders'
MAP = {  # import name -> shim export
 'msvcrt': {'??2@YAPAXI@Z': 'x_malloc', '??3@YAXPAX@Z': 'x_free', '_vsnprintf': 'x_vsnprintf', '_controlfp': 'x_controlfp', '_clearfp': 'x_clearfp', '_setjmp3': 'x_setjmp3'},
 'kernel32': {'GetCurrentThreadId': 'k_tid', 'GetCurrentProcessId': 'k_tid', 'IsProcessorFeaturePresent': 'k_zero1', 'DisableThreadLibraryCalls': 'k_one1',
   'InitializeCriticalSection': 'k_cs1', 'EnterCriticalSection': 'k_cs1', 'LeaveCriticalSection': 'k_cs1', 'DeleteCriticalSection': 'k_cs1', 'Sleep': 'k_cs1', 'GlobalMemoryStatus': 'k_cs1', 'OutputDebugStringA': 'k_cs1',
   'GetModuleHandleA': 'k_zero1', 'LoadLibraryA': 'k_zero1', 'FreeLibrary': 'k_one1', 'GetProcAddress': 'k_zero2', 'IsBadReadPtr': 'k_zero2', 'IsBadWritePtr': 'k_zero2', 'IsBadCodePtr': 'k_zero1', 'IsDBCSLeadByte': 'k_zero1', 'VirtualFree': 'k_zero3', 'GetLastError': 'k_zero0', 'LocalFree': 'k_zero1', 'CloseHandle': 'k_one1', 'CreateMutexA': 'k_zero3', 'WaitForSingleObject': 'k_zero2', 'ReleaseMutex': 'k_one1'},
 'advapi32': {'RegOpenKeyA': 'reg', 'RegQueryValueExA': None, 'RegCloseKey': None}}
class Emu:
    STACK, EXIT = 0x7f000000, 0x0f000000
    def __init__(s):
        u = s.u = Uc(UC_ARCH_X86, UC_MODE_32)
        u.mem_map(0x20000000, 0x30000000); u.mem_map(s.STACK - 0x1000000, 0x1010000); u.mem_map(s.EXIT, 0x10000); u.mem_map(0, 0x1000)
        s.missing = {}
        s.shim = s.load(W + '/shim.dll', None); s.sx = s.exports(s.shim)
        s.dx = s.load(W + '/d3dx9_29.dll', s.resolve); s.dxx = s.exports(s.dx)
        s.msgs = []
        u.hook_add(UC_HOOK_INTR, s.intr)
        u.hook_add(UC_HOOK_MEM_UNMAPPED, s.unmapped); s.fault = None
        s.heap0 = None
        s.call(s.dx.OPTIONAL_HEADER.ImageBase + s.dx.OPTIONAL_HEADER.AddressOfEntryPoint, s.dx.OPTIONAL_HEADER.ImageBase, 1, 0)
    def load(s, path, res):
        p = pefile.PE(path); b = p.OPTIONAL_HEADER.ImageBase; img = p.get_memory_mapped_image()
        size = (max(len(img), p.OPTIONAL_HEADER.SizeOfImage) + 0xffff) & ~0xffff
        s.u.mem_map(b, size); s.u.mem_write(b, bytes(img))
        for d in getattr(p, 'DIRECTORY_ENTRY_IMPORT', []):
            for i in d.imports:
                s.u.mem_write(i.address, struct.pack('<I', res(d.dll.decode().lower().split('.')[0], i.name.decode())))
        return p
    def exports(s, p): return {e.name.decode().lstrip('_') if not e.name.startswith(b'?') else e.name.decode(): p.OPTIONAL_HEADER.ImageBase + e.address for e in p.DIRECTORY_ENTRY_EXPORT.symbols if e.name}
    def resolve(s, dll, name):
        X = {k.split('@')[0]: v for k, v in s.sx.items()}
        for c in (MAP.get(dll, {}).get(name), 'x_' + name.lstrip('_'), 'k_' + name):
            if c and c in X: return X[c]
        a = s.EXIT + 0x100 + 16 * len(s.missing); s.missing[a] = dll + '!' + name
        s.u.mem_write(a, b'\xcd\x81'); return a
    def unmapped(s, u, acc, addr, size, val, _): s.fault = (acc, hex(addr), hex(u.reg_read(UC_X86_REG_EIP))); return False
    rd = lambda s, a, n: bytes(s.u.mem_read(a, n))
    u32 = lambda s, a: struct.unpack('<I', s.rd(a, 4))[0]
    def cstr(s, a):
        out = b''
        while True:
            c = s.rd(a, 64); i = c.find(b'\0')
            if i >= 0: return (out + c[:i]).decode('latin-1')
            out += c; a += 64
    def intr(s, u, no, _):
        if no == 0x81:
            eip = u.reg_read(UC_X86_REG_EIP); n = s.missing.get(eip - 2, '?'); sp = u.reg_read(UC_X86_REG_ESP)
            if n == 'advapi32!RegOpenKeyA': u.reg_write(UC_X86_REG_EAX, 2); u.reg_write(UC_X86_REG_EIP, s.u32(sp)); u.reg_write(UC_X86_REG_ESP, sp + 16); return
            s.fault = ('missing import', n, [hex(s.u32(sp + 4 * k)) for k in range(5)]); u.emu_stop(); return
        f, a = u.reg_read(UC_X86_REG_EAX), u.reg_read(UC_X86_REG_EBX); r = 0
        try: r = s.hyper(f, a)
        except Exception as e: s.fault = ('hyper', f, repr(e)); u.emu_stop()
        u.reg_write(UC_X86_REG_EAX, (r or 0) & 0xffffffff)
    def fmt(s, f, ap):
        out, i = '', 0
        for m in re.finditer(r'%([-+ #0]*)(\*|\d+)?(?:\.(\*|\d+))?(hh|h|ll|l|I64|w)?([diuxXcsSfgeEGp%])', f):
            out += f[i:m.start()]; i = m.end(); fl, w, p, l, c = m.groups()
            if c == '%': out += '%'; continue
            def nxt():
                nonlocal ap; v = s.u32(ap); ap += 4; return v
            if w == '*': w = str(nxt())
            if p == '*': p = str(nxt())
            spec = '%' + fl + (w or '') + ('.' + p if p is not None else '')
            if c in 'fgeEG': v = struct.unpack('<d', s.rd(ap, 8))[0]; ap += 8; out += (spec + c) % v
            elif c in 'sS':
                a = nxt()
                if c == 'S' or l in ('l', 'w'): v = ''.join(chr(x) for x in iter(lambda q=iter(range(a, a + 4096, 2)): struct.unpack('<H', s.rd(next(q), 2))[0], 0))
                elif p is not None: v = s.rd(a, int(p)).split(b'\0')[0].decode('latin-1') if int(p) else ''
                else: v = s.cstr(a) if a else '(null)'
                out += (spec + 's') % v
            elif c == 'c': out += (spec + 'c') % chr(nxt() & 255)
            elif c in 'di': v = nxt(); out += (spec + 'd') % (v - (1 << 32) if v >> 31 else v)
            else: out += (spec + {'p': 'X', 'u': 'd'}.get(c, c)) % nxt()
        return out + f[i:]
    def hyper(s, f, a):
        if f == 1:
            d, n, fp, ap = struct.unpack('<4I', s.rd(a, 16)); t = s.fmt(s.cstr(fp), ap).encode('latin-1', 'replace')
            s.u.mem_write(d, t[:n] + (b'\0' if len(t) < n else b'')) if n else 0
            return len(t) if len(t) <= n else -1
        if f == 2:
            src, fp = s.cstr(s.u32(a)), s.cstr(s.u32(a + 4)); ap = a + 8; cnt = pos = 0
            for m in re.finditer(r'\s+|%(\d*)(l?)([duxXfgsc])|[^%\s]', fp):
                while m.group(3) != 'c' and pos < len(src) and src[pos].isspace(): pos += 1
                if m.group().isspace(): continue
                if not m.group(3):
                    if src[pos:pos + 1] != m.group(): return cnt
                    pos += 1; continue
                pat = {'d': r'[-+]?\d+', 'u': r'\d+', 'x': r'(?:0[xX])?[0-9a-fA-F]+', 'X': r'(?:0[xX])?[0-9a-fA-F]+', 'f': r'[-+]?(\d+\.?\d*|\.\d+)([eE][-+]?\d+)?', 'g': r'[-+]?(\d+\.?\d*|\.\d+)([eE][-+]?\d+)?', 's': r'\S+', 'c': r'.'}[m.group(3)]
                q = re.compile(pat).match(src[pos:pos + int(m.group(1))] if m.group(1) else src[pos:])
                if not q: return cnt or (-1 if pos >= len(src) else 0)
                pos += q.end(); p = s.u32(ap); ap += 4; cnt += 1; v = q.group(); k = m.group(3)
                s.u.mem_write(p, struct.pack('<i', int(v)) if k == 'd' else struct.pack('<I', int(v, 16 if k in 'xX' else 10) & 0xffffffff) if k in 'uxX' else struct.pack('<d' if m.group(2) else '<f', float(v)) if k in 'fg' else v.encode() + (b'\0' if k == 's' else b''))
            return cnt
        if f == 3:
            m = re.match(r'\s*[-+]?(\d+\.?\d*|\.\d+)([eE][-+]?\d+)?', s.cstr(s.u32(a))); s.u.mem_write(s.u32(a + 4), struct.pack('<d', float(m.group()) if m else 0.0)); return 0
        if f == 99: s.fault = ('unhandled',); s.u.emu_stop(); return 0
        x, y = struct.unpack('<2d', s.rd(a, 16))
        try:
            r = {10: lambda: float(math.floor(x)), 11: lambda: float(math.ceil(x)), 12: lambda: math.ldexp(x, int(y)), 13: lambda: math.frexp(x)[0], 14: lambda: float(math.frexp(x)[1]), 15: lambda: float(math.trunc(x)),
                 20: lambda: math.cosh(x), 21: lambda: math.exp(x), 22: lambda: math.sinh(x), 23: lambda: math.tanh(x), 24: lambda: math.asin(x), 25: lambda: math.acos(x), 26: lambda: math.sqrt(x), 27: lambda: math.pow(x, y), 28: lambda: math.fmod(x, y)}[f]()
        except (ValueError, OverflowError): r = x if x - x else math.nan
        s.u.mem_write(a + 16, struct.pack('<d', r)); return 0
    def call(s, fn, *args, this=None):
        u = s.u; sp = s.STACK - 0x1000 - 4 * (len(args) + 1); s.fault = None
        u.mem_write(sp, struct.pack('<%dI' % (len(args) + 1), s.EXIT, *[x & 0xffffffff for x in args])); u.reg_write(UC_X86_REG_ESP, sp); u.reg_write(UC_X86_REG_EBP, 0)
        u.reg_write(UC_X86_REG_FPCW, 0x27f)
        try: u.emu_start(fn, s.EXIT)
        except UcError as e: s.fault = s.fault or ('uc', str(e), hex(u.reg_read(UC_X86_REG_EIP)))
        if s.fault: raise RuntimeError(str(s.fault))
        return u.reg_read(UC_X86_REG_EAX)
    def alloc(s, b): a = s.call(s.sx['x_malloc'], len(b) + 4); s.u.mem_write(a, b + b'\0\0\0\0'); return a
    vt = lambda s, o, i: s.u32(s.u32(o) + 4 * i)
    def blob(s, b): p = s.call(s.vt(b, 3), b); n = s.call(s.vt(b, 4), b); return s.rd(p, n)
    def compile(s, src, defs):
        out = s.alloc(bytes(16)); p = s.alloc(src)
        d = s.alloc(b''.join(struct.pack('<2I', s.alloc(k.encode()), s.alloc(str(v).encode())) for k, v in defs.items()) + bytes(8))
        hr = s.call(s.dxx['D3DXCreateEffectCompiler'], p, len(src), d, 0, 0, out, out + 4); c, e = s.u32(out), s.u32(out + 4)
        if hr >> 31 or not c: return None, 'parse %08x %s' % (hr, s.blob(e).rstrip(b'\0').decode('latin-1') if e else '')
        hr = s.call(s.vt(c, 59), c, 0, out + 8, out + 12); f, e = s.u32(out + 8), s.u32(out + 12)
        if hr >> 31 or not f: return None, 'compile %08x %s' % (hr, s.blob(e).rstrip(b'\0').decode('latin-1') if e else '')
        return s.blob(f), ''
def flatten(d, name, idx=None):
    idx = idx or {f.lower(): f for f in os.listdir(d)}
    t = open(os.path.join(d, idx[name.lower()]), 'rb').read().replace(b'\r\n', b'\n')
    return re.sub(rb'(?m)^[ \t]*#[ \t]*include[ \t]+"([^"]+)".*$', lambda m: flatten(d, m.group(1).decode(), idx) + b'\n', t)
def job(line):
    src, dst, defs = line.split('|'); name = src.split('\\')[-1]
    e = Emu()
    try: b, err = e.compile(flatten(W + '/fx', name), dict(x.split('=') for x in defs.split(';') if x))
    except RuntimeError as x: b, err = None, 'EMU ' + str(x)
    if b: open(W + '/bin/' + dst.split('\\')[-1], 'wb').write(b)
    return dst.split('\\')[-1], len(b or b''), err
if __name__ == '__main__':
    jobs = open(W + '/jobs.txt').read().split('\n')[:-1]
    if len(sys.argv) > 2: jobs = [j for j in jobs if re.search(sys.argv[2], j)][:int(sys.argv[3]) if len(sys.argv) > 3 else None]
    from multiprocessing import Pool
    ok = 0
    with Pool(8) as p, open(W + '/results.txt', 'w') as log:
        for n, size, err in p.imap_unordered(job, jobs):
            ok += size > 0; print(('OK  ' if size else 'FAIL'), n, size, err[:400], file=log, flush=True)
            if not size and len(jobs) < 20: print('FAIL', n, err[:600])
    print(f'{ok}/{len(jobs)} compiled')
