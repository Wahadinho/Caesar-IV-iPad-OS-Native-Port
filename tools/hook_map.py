"""List every call from game code into the wrapper and the API each hook fronts."""
import json, re, struct, sys
from collections import Counter, defaultdict
import trace_wrapper as T
d, B, IAT = T.d, T.B, T.IAT
lo, hi = 0x1000, 0x1000 + 0x5949aa
rel = lambda i: i + 5 + struct.unpack_from('<i', d, i + 1)[0]
sites = defaultdict(list)
for m in re.finditer(b'[\xe8\xe9]', d[lo:hi - 6]):
    i = lo + m.start(); t = rel(i)
    if 0x9cd000 <= t < 0xb3b60a: sites[t + B].append((i + B, d[i], d[i + 5]))
direct = set()
for m in re.finditer(rb'\xff[\x15\x25]|\x8b[\x05\x0d\x15\x1d\x25\x2d\x35\x3d]|\xa1', d[lo:hi - 6]):
    i = lo + m.start(); a = struct.unpack_from('<I', d, i + (1 if d[i] == 0xa1 else 2))[0]
    if a in IAT: direct.add(IAT[a])
print('imports referenced directly by game text', len(direct))
for t, s in sorted(sites.items(), key=lambda x: -len(x[1])):
    r, j, b, e, more = T.trace(t)
    api = [v.split('!')[1] for (k, v), n in e.items() if k == 'api' and '!' in v]
    rets = sorted({i.op_str or '0' for i in r if i.mnemonic.startswith('ret')})
    print(hex(t), 'sites', len(s), 'op/fill', {f'{a:02x}/{f:02x}': n for (a, f), n in Counter((a, f) for _, a, f in s).items()}, 'ret', rets, 'APIs', api[:9], hex(s[0][0]))
need = 'CreateFileA CreateFileW ReadFile WriteFile CloseHandle SetFilePointer SetFilePointerEx GetFileSize GetFileSizeEx CreateFileMappingA CreateFileMappingW MapViewOfFile UnmapViewOfFile LoadLibraryA LoadLibraryW FreeLibrary GetProcAddress CoCreateInstance ExitProcess TerminateProcess FlushFileBuffers SetEndOfFile GetFileType GetFileAttributesA GetFileAttributesW FindFirstFileA GetModuleHandleA GetModuleFileNameA ExitThread DuplicateHandle'.split()
names = {x.split('!')[1] for x in direct}
print('not referenced directly by game text:', [n for n in need if n not in names])
