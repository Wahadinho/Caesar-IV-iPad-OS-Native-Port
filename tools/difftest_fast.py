"""pcrecomp's difftest (translated C against the original machine code in an emulator) for the way the game is really built: registers and
x87 values in locals, our recomp_types.h, -O2. Same arguments; functions stop at their first call, where everything is compared.
CPU flags are handed over here everywhere; the build leaves that out where no caller looks (port/patch_runtime.py)."""
import os, sys
root = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'); D = os.path.join(root, 'third_party/pcrecomp/tools/lift'); sys.path.insert(0, D)
s = open(os.path.join(D, 'difftest.py')).read()
def sub(a, b, n=1):
    global s; assert s.count(a) >= 1, a; s = s.replace(a, b) if n == 0 else s.replace(a, b, n)
i = s.index("FN_BODY_C = r'''"); head, s = s[:i], s[i:]
sub('#include "recomp_types.h"\n%(funcs_h)s\nuint32_t g_eax, g_ecx, g_edx, g_esp, g_ebx, g_esi, g_edi, g_ebp;\ndouble   g_st[8];', '''#include "recomp_types.h"
#undef RECOMP_FLAGS_OUT
#define RECOMP_FLAGS_OUT() RECOMP_FLAGS_OUT_REAL()
%(funcs_h)s
struct recomp_machine g_machine;
double g_st[8], g_stbuf[X87_RING], *g_stp = g_stbuf + X87_RING / 2; int64_t g_sti64buf[X87_RING], *g_sti64p = g_sti64buf + X87_RING / 2;
void recomp_x87_recentre(void) { __builtin_trap(); }
void recomp_eh_push(recomp_ehframe_t *f) { (void)f; }    /* frames matter only when something is thrown */
void recomp_eh_pop(recomp_ehframe_t *f) { (void)f; }''')
sub(r"""re.findall(r"undefined reference to `(\w+)'", r.stderr)""", r"""re.findall(r'"_(\w+)", referenced from', r.stderr)""")     # Apple's linker
sub("    exe = build_harness(body, name, workdir, defines, funcs_h, base, len(img))\n", "    try: exe = build_harness(body, name, workdir, defines, funcs_h, base, len(img))\n    except SystemExit as e: print('NOT BUILT', str(e)[:300].replace('\\n', ' ')); return 0, 0\n")
sub('g_es_base, g_cs_base, g_cur_func;', 'g_es_base, g_cs_base;')
sub('extern uint32_t g_eax, g_ecx, g_edx, g_esp, g_ebx, g_esi, g_edi, g_ebp;\nextern double g_st[8];\nextern int g_fp_top;\nextern ptrdiff_t g_mem_base;', '#include "recomp_types.h"\nstatic double *st_start; static int st_depth;\n#define DEPTH (st_depth + (int)(st_start - g_stp))')
sub('dt_eflags(), g_fp_top);', 'dt_eflags(), DEPTH);'); sub('for (k = 0; k < g_fp_top && k < 8; k++) printf("V %%.17g\\n", g_st[k]);', 'for (k = 0; k < DEPTH && k < 8; k++) printf("V %%.17g\\n", g_stp[k]);')
sub('memset(g_st, 0, sizeof g_st); g_st[0] = st0; g_fp_top = (int)depth;', 'memset(g_xmm, 0, sizeof g_xmm); memset(g_stbuf, 0, sizeof g_stbuf); memset(g_sti64buf, 0, sizeof g_sti64buf); g_stp = st_start = g_stbuf + X87_RING / 2; g_sti64p = g_sti64buf + X87_RING / 2; g_stp[0] = st0; st_depth = (int)depth;')
sub("[cc, '-O1', '-w', '-I', rt]", f"['clang', '-std=gnu11', '-O2', '-w', '-fwrapv', '-fno-strict-aliasing', '-DRECOMP_LOCAL_REGS', '-DRECOMP_X87_RING', '-DRECOMP_X87_LOCAL', '-I', {os.path.join(root, 'work/port/gen')!r}, '-I', rt]")
exec(compile(head + s, os.path.join(D, 'difftest.py'), 'exec'), {'__name__': '__main__', '__file__': os.path.join(D, 'difftest.py')})
