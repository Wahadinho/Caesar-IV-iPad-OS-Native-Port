"""Reference half of the exception differential test: original bytes under Unicorn, exceptions decided by the game's
own (Microsoft's) _CxxThrowException, __CxxFrameHandler, unwinder and catch caller. Only what Windows itself supplies
is emulated here: RaiseException's walk of the handler chain, RtlUnwind, and a few trivial calls."""
import json, re, struct, sys
from collections import Counter
from multiprocessing import Pool
from unicorn import *
from unicorn.x86_const import *
J = json.load(open('work/host/ehdiff.json')); CASES = J['cases']
OWN = {int(a): dict(map(tuple, v)) for a, v in J['own'].items()}; CALLEE = {int(a): v for a, v in J['callee'].items()}; OBJS = {int(a): v for a, v in J['objs'].items()}; SITES = {int(a): v for a, v in J['sites'].items()}; REAL = set(J['real'])
IMP = {}; names = [m for f in ('hooks', 'imports') for m in re.findall(r'\{0x\w+, "([^"]+)"\}', open(f'tools/host/{f}.inc').read())]
for i, n in enumerate(names): IMP[0xF0000000 + 16 * i] = n.split('!')[1]
SCR, AUX, M32 = 0x0e000000, 0x0e020000, 0xffffffff
def mix(a, b):
    M = (1 << 64) - 1; x = ((a << 32 | b) + 0x9E3779B97F4A7C15) & M; x = (x ^ x >> 30) * 0xBF58476D1CE4E5B9 & M; x = (x ^ x >> 27) * 0x94D049BB133111EB & M; return (x ^ x >> 31) & M32
ODD = 'EHODD' in __import__('os').environ
def val(a, b):
    x = mix(a & M32, b); m, y = x % 20, x // 20
    return SCR + 64 + 16 * (y % 2048) if m < (10, 18, 5)[(a & M32) % 3] else y % 8 if ODD else (4, 0, y // 3 % 64 * 4)[y % 3]
R = dict(eax=UC_X86_REG_EAX, ebx=UC_X86_REG_EBX, ecx=UC_X86_REG_ECX, edx=UC_X86_REG_EDX, esi=UC_X86_REG_ESI, edi=UC_X86_REG_EDI, ebp=UC_X86_REG_EBP, esp=UC_X86_REG_ESP, eip=UC_X86_REG_EIP)
RETS, NODE, STOP = 0xF1000000, 0xF2000000, 0xDEAD0000
class Ref:
    def __init__(s):
        u = s.u = Uc(UC_ARCH_X86, UC_MODE_32); s.mapped = set(); f = open('work/host/snapshot.bin', 'rb')
        s.esp0, s.teb, s.base, _ = struct.unpack('<4I', f.read(16)); s.tls = struct.unpack('<64I', f.read(256)); s.code = None
        u.hook_add(UC_HOOK_MEM_UNMAPPED, s.unmapped)
        while h := f.read(8):
            a, n = struct.unpack('<2I', h); s.touch(a, n); u.mem_write(a, f.read(n))
        for a in (0xF0000000, RETS, NODE, STOP, SCR, AUX): s.touch(a, 0x10000)
        # 32-bit mode ignores FS_BASE: give fs a real descriptor (selector 8) whose base is the thread block
        s.touch(0xF3000000, 0x1000); b = s.teb
        u.mem_write(0xF3000008, struct.pack('<HHBBBB', 0xffff, b & 0xffff, b >> 16 & 0xff, 0x93, 0xcf, b >> 24))
        u.mem_write(0xF3000010, struct.pack('<2Q', 0x00cf9b000000ffff, 0x00cf93000000ffff)); u.reg_write(UC_X86_REG_GDTR, (0, 0xF3000000, 0xff, 0))
        # loading any segment recomputes the operand and stack sizes, so load them all as flat 32-bit
        for r, v in ((UC_X86_REG_CS, 0x10), (UC_X86_REG_SS, 0x18), (UC_X86_REG_DS, 0x18), (UC_X86_REG_ES, 0x18), (UC_X86_REG_FS, 8)): u.reg_write(r, v)
        s.clean = {}
        u.hook_add(UC_HOOK_MEM_WRITE, s.wrote); u.hook_add(UC_HOOK_BLOCK, s.block)
        s.saved = u.context_save()
    def touch(s, a, n):
        for p in range(a >> 16, (a + n + 0xffff) >> 16):
            if p not in s.mapped and p <= 0xffff: s.u.mem_map(p << 16, 0x10000); s.mapped.add(p)
    def unmapped(s, u, acc, a, n, v, _): s.touch(a, n); return True
    def wrote(s, u, acc, a, n, v, _):
        for p in range(a >> 12, ((a + n - 1) >> 12) + 1):
            p &= 0xfffff   # a write at the very top wraps round to address 0
            if p not in s.clean:
                s.touch(p << 12, 4096); s.clean[p] = bytes(s.u.mem_read(p << 12, 4096))
    g = lambda s, r: s.u.reg_read(R[r])
    def w(s, **k):
        for r, v in k.items(): s.u.reg_write(R[r], v & M32)
    m = lambda s, a: struct.unpack('<I', s.u.mem_read(a, 4))[0]
    def mw(s, a, *v):
        s.wrote(None, 0, a, 4 * len(v), 0, 0); s.u.mem_write(a, struct.pack('<%dI' % len(v), *[x & M32 for x in v]))
    def push(s, v): e = s.g('esp') - 4; s.mw(e, v); s.w(esp=e)
    # ---- where the machine is
    def block(s, u, a, n, _):
        if a in s.own:
            if not s.inown and a in s.resume_at: s.resumed += 1
            s.inown = True; x = a
            while x in s.own and x + s.own[x] < a + n: x += s.own[x]
            s.last = x; return
        ext = s.inown and (s.last is not None and bytes(u.mem_read(s.last, 1))[0] not in (0xc2, 0xc3))
        if ext and a not in REAL or a >= 0xF0000000 or a == STOP: s.todo = ('stub' if ext else 'sys', a); u.emu_stop(); return
        s.inown = False
        if a in OBJS: s.todo = ('obj', a); u.emu_stop()
    def obj(s, va):
        """The runtime destroying or copying an exception object."""
        esp = s.g('esp'); s.hash = ((s.hash ^ va ^ s.g('ecx') << 32) * 0x100000001B3) & ((1 << 64) - 1); s.nobj += 1
        s.w(eip=s.m(esp), esp=esp + 4 + OBJS[va], eax=0, ecx=0xC1C1C1C1, edx=0xD2D2D2D2)
    def stub(s, va):
        esp = s.g('esp'); ebp = s.g('ebp'); rec = s.m(s.teb); st = s.m(rec + 8); st -= (st >> 31) << 32; s.k += 1
        if s.k > 1500: return 3
        s.hash = ((s.hash ^ va ^ ebp << 32) * 0x100000001B3) & ((1 << 64) - 1)
        site = s.last; pops = SITES.get(site) if site in SITES else CALLEE.get(va)
        if pops == 0x10000 or not s.inj and rec != s.base and s.lo <= st <= s.hi:
            s.inj = 1; td = s.ty or AUX + 0x200
            s.mw(AUX, 0, 0, 0, AUX + 0x40); s.mw(AUX + 0x40, 1, AUX + 0x60); s.mw(AUX + 0x60, 1, td, 0, M32, 0, 4, 0); s.mw(AUX + 0x100, 0xABCD1234); s.mw(AUX + 0x200, 0, 0, 0x482e)
            s.push(AUX); s.push(AUX + 0x100); s.push(STOP); s.inown = False; s.w(eip=0x6ACC7F); return
        if pops is None: raise RuntimeError('no pops %x at %x' % (va, site))
        s.inown = s.m(esp) in s.own   # a destructor reached by `jmp` from an unwind step returns to the runtime
        s.w(eip=s.m(esp), esp=esp + 4 + pops, eax=val(s.seed, s.k), ecx=0xC1C1C1C1, edx=0xD2D2D2D2)
    # ---- Windows' half of exception handling
    def ask(s, ctx):
        """Call the next frame's handler, the way ntdll does: with its own node on the chain."""
        while True:
            fr = ctx['fr']
            if ctx['kind'] == 'unwind' and fr == ctx['target']: s.w(esp=ctx['esp'] + 20, eip=ctx['ret'], eax=ctx['val'], **ctx['regs']); s.mw(s.teb, fr); return
            if fr in (M32, 0) or fr == s.base: return 2 if ctx['kind'] == 'raise' else 5
            if s.m(fr + 4) == NODE:
                ctx['fr'] = s.m(fr); 
                if ctx['kind'] == 'unwind': s.mw(s.teb, ctx['fr'])
                continue
            i = len(s.ctxs); s.ctxs.append(ctx); sp = ctx['sp']; s.mw(sp - 8, s.m(s.teb), NODE); s.mw(s.teb, sp - 8)
            s.mw(sp - 0x1c, RETS + 16 * i, ctx['rec'], fr, ctx['cx'], sp - 0x20); s.w(esp=sp - 0x1c, eip=s.m(fr + 4)); ctx['node'] = sp - 8; return
    def sys(s, a):
        esp = s.g('esp'); A = lambda i: s.m(esp + 4 + 4 * i)
        if a == STOP: return 1
        if a >= RETS and a < NODE:
            ctx = s.ctxs[(a - RETS) // 16]; del s.ctxs[(a - RETS) // 16:]; assert s.g('eax') == 1, 'disposition %x' % s.g('eax')
            s.mw(s.teb, s.m(ctx['node'])); ctx['fr'] = s.m(ctx['fr'])
            if ctx['kind'] == 'unwind': s.mw(s.teb, ctx['fr'])
            return s.ask(ctx)
        n = IMP.get(a); s.calls[n] += 1
        ret = lambda k, v: s.w(eax=v, eip=s.m(esp), esp=esp + 4 + 4 * k)
        if n == 'RaiseException':
            k, p = A(2), A(3); rec = esp - 0x400; args = [s.m(p + 4 * i) for i in range(k)]; s.mw(rec, A(0), A(1), 0, s.m(esp), k, *args); s.mw(rec + 0x50, *[0] * 64)
            return s.ask(dict(kind='raise', fr=s.m(s.teb), rec=rec, cx=rec + 0x50, sp=rec - 0x40))
        if n == 'RtlUnwind':
            rec = A(2); cx = esp - 0x300
            if not rec: rec = esp - 0x400; s.mw(rec, 0xC0000027, 0, 0, s.m(esp), 0)
            s.mw(rec + 4, s.m(rec + 4) | (2 if A(0) else 6))
            return s.ask(dict(kind='unwind', target=A(0), fr=s.m(s.teb), rec=rec, cx=cx, sp=esp - 0x440, esp=esp, ret=s.m(esp), val=A(3), regs={r: s.g(r) for r in ('ebx', 'esi', 'edi', 'ebp')}))
        if n == 'TlsGetValue': return ret(1, s.tls[A(0) & 63])
        if n in ('GetLastError',): return ret(0, 0)
        if n in ('SetLastError', 'EnterCriticalSection', 'LeaveCriticalSection'): return ret(1, 0)
        if n in ('IsBadReadPtr', 'IsBadWritePtr'): return ret(2, 0)
        if n == 'IsBadCodePtr': return ret(1, 0)
        if n in ('GetModuleHandleA', 'GetModuleHandleW'): return ret(1, 0x77000000 if A(0) else 0x400000)
        if n == 'GetProcAddress': w = bytes(s.u.mem_read(A(1), 40)).split(b'\0')[0].decode(); return ret(2, next((k for k, v in IMP.items() if v == w), 0))
        if n == 'GetCurrentThreadId': return ret(0, 0x1234)
        raise RuntimeError('import %s (%x)' % (n, a))
    def run(s, c, seed0):
        for p, b in s.clean.items(): s.u.mem_write(p << 12, b)
        s.clean = {}; s.u.context_restore(s.saved); F, s.lo, s.hi, s.ty, _ = CASES[c]; s.own = OWN[F]; s.resume_at = RES[F]; s.seed = seed0 + 1000 * c + 1 + int(__import__('os').environ.get('EHSEED', 0))
        s.k = s.inj = s.resumed = s.nobj = 0; s.hash = 0; s.ctxs = []; s.inown = False; s.last = None; s.calls = Counter()
        s.mw(SCR, *[val(s.seed ^ 0x5a5a0000, i) for i in range(0x4000)]); s.mw(s.esp0 - 0x2000, *[val(s.seed ^ 0x3c3c0000, i) for i in range(0x800)]); s.w(esp=s.esp0)
        for i in range(16): s.push(val(s.seed ^ 0xa5a50000, i))
        args = s.g('esp'); s.push(STOP); s.w(ecx=SCR + 0x100, edx=0, eax=0, ebx=0x11111111, esi=0x22222222, edi=0x33333333, ebp=0x44444444, eip=F)
        s.u.reg_write(UC_X86_REG_EFLAGS, 0x202); s.u.reg_write(UC_X86_REG_FPCW, 0x27f); ev = None; steps = 0
        while ev is None:
            s.todo = None
            try: s.u.emu_start(s.g('eip'), 0xF4000000, count=1500000)
            except UcError as e: return dict(event=5, why='%s at %x' % (e, s.g('eip')), inj=s.inj, k=s.k)
            if not s.todo: return dict(event=4, inj=s.inj, k=s.k)
            s.w(eip=s.todo[1]); ev = getattr(s, s.todo[0])(s.todo[1])
        regs = [s.g(r) for r in ('eax', 'ebx', 'esi', 'edi', 'ebp', 'esp')] + [s.m(s.teb)] if ev != 2 else [0] * 7
        return dict(event=ev, inj=s.inj, k=s.k, regs=regs, hash=s.hash, mem=bytes(s.u.mem_read(SCR, 0x10000)), stk=bytes(s.u.mem_read(args, 64)) if ev == 1 else bytes(64), resumed=s.resumed, nobj=s.nobj)
from catch_audit import ends
import eh32, catch_audit as ca
RES = {a: {x for k in [0] for h in J['handlers'][str(a)] for x in ends(h) if isinstance(x, int)} for a in OWN}
def work(c):
    r = Ref(); N = open('work/host/native.bin', 'rb'); Z = 65656; out = []
    for seed in range(SEEDS):
        N.seek((c * SEEDS + seed) * Z); b = N.read(Z); v = struct.unpack_from('<12IQ', b); nat = dict(event=v[2], inj=v[3], k=v[4], regs=list(v[5:12]), hash=v[12], mem=b[56:56 + 0x10000], stk=b[56 + 0x10000:56 + 0x10040])
        assert v[0] == c and v[1] == seed
        try: ref = r.run(c, seed)
        except Exception as e: out.append((c, seed, 'harness', repr(e), nat['inj'], 0, 0)); r = Ref(); continue
        bad = [k for k in ('event', 'inj', 'k', 'regs', 'hash', 'mem', 'stk') if ref.get(k) != nat[k]]
        where = [hex(SCR + i) for i in range(0, 0x10000, 4) if ref.get('mem') and ref['mem'][i:i+4] != nat['mem'][i:i+4]][:6] if 'mem' in bad[:1] else ''
        if nat['event'] not in (1, 2, 3) and ref['event'] not in (1, 2, 3): bad = ['inconclusive']
        out.append((c, seed, 'inconclusive' if bad == ['inconclusive'] else 'differs ' + ','.join(bad) if bad else 'match', (nat['event'], ref['event'], [hex(x) for x in nat['regs']], [hex(x) for x in ref.get('regs', [])], nat['k'], ref['k'], ref.get('why'), where) if bad else nat['event'], nat['inj'], ref.get('resumed', 0), ref.get('nobj', 0)))
    return out
if __name__ == '__main__':
    SEEDS = 48
    with Pool(10) as p: L = [x for l in p.imap_unordered(work, range(len(CASES))) for x in l]
    print(Counter(x[2] for x in L)); thrown = [x for x in L if x[4]]
    print('runs with a throw', len(thrown), 'of which match', sum(x[2] == 'match' for x in thrown), '; reference resumed in', sum(x[5] > 0 for x in thrown))
    print('exception objects copied or destroyed by the reference:', sum(x[6] for x in L), 'in', sum(x[6] > 0 for x in L), 'runs, of which match', sum(x[6] > 0 and x[2] == 'match' for x in L))
    hit = {x[0] for x in thrown if x[2] == 'match' and x[5]}; res = {i for i, x in enumerate(CASES) if x[4]}
    print('resuming catch blocks proven', len(hit & res), 'of', len(res), '; not reached', [hex(CASES[i][0]) for i in sorted(res - hit)])
    seen = Counter()
    for x in L:
        if x[2] != 'match' and seen[(x[0], x[2])] < 1: seen[(x[0], x[2])] += 1; print(hex(CASES[x[0]][0]), x)
else: SEEDS = 48
