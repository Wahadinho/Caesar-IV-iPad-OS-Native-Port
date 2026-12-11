"""Find every MSVC exception frame a function installs, whatever its prologue looks like.

pcrecomp's eh32.frame knows the common layouts, and its driver shows it 12 instructions. CaesarIV.exe also has
frames with an offset frame pointer (lea ebp, [esp-N]), a realigned stack (push ebx; mov ebx, esp; and esp, -16)
and a security cookie long enough to push `mov fs:[0], eax` past instruction 12. All of them still push a handler
stub that names a FuncInfo and then store to fs:[0], so that is what this looks for.
The frame offset is not worked out: the runtime finds the owner by stack extent (make_eh_mac.py).
"""
import eh32
_upstream = eh32.frame
def frame(md, read, insns):
    r = _upstream(md, read, insns)
    if r and r[0] or not insns: return r
    a, handler = insns[0].address, None
    for k, i in enumerate(md.disasm(read(a, 160) or b'', a)):
        if k > 40 or i.mnemonic in ('ret', 'int3', 'jmp'): break
        if i.mnemonic == 'push' and i.op_str.startswith('0x') and handler is None:
            fi = eh32.funcinfo(read, int(i.op_str, 16)) if int(i.op_str, 16) > 0x10000 and read(int(i.op_str, 16), 4) else None
            if fi: handler = fi
        if i.mnemonic == 'mov' and i.op_str.startswith('dword ptr fs:[0], ') and handler:
            out = set().union(*[eh32.funclet_returns(md, read, f) for f in eh32.catch_funclets(read, handler)], set())
            return out, 4
    return r
