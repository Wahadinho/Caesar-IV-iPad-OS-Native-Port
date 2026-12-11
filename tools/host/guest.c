#include "guest.h"
uint32_t g_eax, g_ecx, g_edx, g_esp, g_ebx, g_esi, g_edi, g_ebp, g_fs_base, g_gs_base, g_es_base, g_cs_base, g_ds_base, g_ss_base;
uint32_t g_cur_func, g_icall_trace[ICALL_TRACE_SIZE], g_icall_from[ICALL_TRACE_SIZE], g_icall_trace_idx, g_icall_count, g_mxcsr = 0x1f80;
double g_st[8]; int g_fp_top; uint16_t g_fpu_cw = 0x27f, g_seg_cs = 0x23, g_seg_ds = 0x2b, g_seg_es = 0x2b, g_seg_fs = 0x53, g_seg_gs = 0x2b, g_seg_ss = 0x2b; uint64_t g_mm[8];
__attribute__((aligned(16))) xmm_t g_xmm[8];
int guest_map(const char *exe) {
    void *want = (void *)(uintptr_t)RECOMP_MEM_BASE;
    if (mmap(want, 1ull << 32, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE | MAP_FIXED, -1, 0) != want) return perror("mmap"), 0;
    FILE *f = fopen(exe, "rb"); if (!f) return perror(exe), 0;
    fread((void *)ADDR(0x400000), 1, 0xdcd000 - 0x400000, f); /* game sections: raw offset == RVA; leave the wrapper out */
    fseek(f, 0xb3c000, SEEK_SET); fclose(f);
    g_fs_base = 0x7efdd000; MEM32(g_fs_base) = 0xffffffff; MEM32(g_fs_base + 0x18) = g_fs_base;
    g_esp = 0x7f000000; eh32_standalone_init(); return 1;
}
