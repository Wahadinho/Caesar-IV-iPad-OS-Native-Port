"""Find an image's functions with pcrecomp's disasm32, decoding each instruction once: disasm.py <image> --seed-functions <json> -o <json>.

disasm32 decodes every function from its start. Where thousands of functions share long stretches of code, as in D3DX's shader
compiler, it decodes and keeps those stretches thousands of times: d3dx9_29.dll took 23 minutes and 20 GB. The instruction at an
address is always the same, so here all functions share one copy of it. The functions found are the same, byte for byte."""
import os, sys
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); PC = os.path.join(ROOT, 'third_party', 'pcrecomp', 'tools')
sys.path[:0] = [os.path.join(PC, 'disasm'), os.path.join(PC, 'pe')]
import disasm32

class Shared(disasm32.Instruction):
    """An instruction many functions hold. disasm32 drops a function's operand lists once it is done with them; another may still need these."""
    @property
    def operands(self): return self.ops
    @operands.setter
    def operands(self, v):
        if v is not None: self.ops = v

each = disasm32.Disassembler.disassemble_at
def disassemble_at(self, va, max_bytes=4096):
    """The same instructions as disasm32's own: they stop at the first byte that can't be decoded, or that isn't whole in the window."""
    off = self._va_to_offset(va)
    if off is None: yield from each(self, va, max_bytes); return
    adj = off - va; seen = self.__dict__.setdefault('seen', {}).setdefault((adj, self.light_operands), {}); end = va + min(max_bytes, len(self.pe_data) - off)
    while va < end:
        if va not in seen:
            seen[va] = None      # what stays if nothing can be decoded here
            for q in self.md.disasm(self.pe_data[va + adj:va + adj + 240], va, count=16):      # 16 instructions of at most 15 bytes
                if seen.get(q.address): break
                ops = [disasm32._LightOp(o) for o in q.operands] if self.light_operands else list(q.operands)
                seen[q.address] = Shared(q.address, q.size, q.mnemonic, q.op_str, bytes(q.bytes), ops)
        q = seen[va]
        if q is None or va + q.size > end: return
        yield q
        va += q.size
disasm32.Disassembler.disassemble_at = disassemble_at

if __name__ == '__main__':
    if os.environ.get('TABLE_LIMIT'): disasm32.table_entries.__defaults__ = (int(os.environ['TABLE_LIMIT']),)
    sys.exit(disasm32.main(sys.argv[1:]))
