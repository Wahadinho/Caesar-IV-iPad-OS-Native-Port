// Miles and Bink, silent for now: the driver opens, samples "play" and finish after a plausible time, movies do not open.
#include "port.h"
static struct { uint32_t used, rate, loops, pos, started, len; float vol, pan; } S[64];
#define HS(h) (S[((h) - 0xA1000000u) / 16 & 63])
static uint32_t started_status(uint32_t h) { return S[(h - 0xA1000000u) / 16 & 63].started ? 4 : 2; }     // SMP_PLAYING : SMP_DONE
static uint32_t pref[64];
static void a_startup(void) { RET(1, 0); }
static void a_shutdown(void) { RET(0, 0); }
static void a_set_redist(void) { RET(A32(0), 1); }
static void a_open(void) { RET(0xA0000000u, 4); }
static void a_close(void) { RET(0, 1); }
static void a_set_pref(void) { uint32_t i = A32(0) & 63, o = pref[i]; pref[i] = A32(1); RET(o, 2); }
static void a_get_pref(void) { RET(pref[A32(0) & 63], 1); }
static void a_alloc(void) { for (uint32_t i = 0; i < 64; i++) if (!S[i].used) { memset(&S[i], 0, sizeof S[i]); S[i].used = 1; S[i].rate = 44100; RET(0xA1000000u + 16 * i, 1); } RET(0, 1); }
static void a_release(void) { HS(A32(0)).used = 0; RET(0, 1); }
static void a_init(void) { uint32_t h = A32(0); HS(h).started = 0; HS(h).rate = 44100; HS(h).loops = 1; RET(0, 1); }
static void a_file(void) { uint32_t h = A32(0), n = A32(3); HS(h).len = n; RET(1, 5); }                   // (S, suffix, image, size, block)
static void a_start(void) { HS(A32(0)).started = hle_ticks_ms() | 1; RET(0, 1); }
static void a_end(void) { HS(A32(0)).started = 0; RET(0, 1); }
static void a_status(void) { uint32_t h = A32(0); if (HS(h).started && HS(h).loops && hle_ticks_ms() - HS(h).started > 500 + HS(h).len / 16) HS(h).started = 0; RET(started_status(h), 1); }
static void a_loops(void) { HS(A32(0)).loops = A32(1); RET(0, 2); }
static void a_rate_set(void) { HS(A32(0)).rate = A32(1); RET(0, 2); }
static void a_rate(void) { RET(HS(A32(0)).rate, 1); }
static void a_pos(void) { RET(HS(A32(0)).pos, 1); }
static void a_pos_set(void) { HS(A32(0)).pos = A32(1); RET(0, 2); }
static void a_ms(void) { uint32_t h = A32(0); if (A32(1)) MEM32(A32(1)) = HS(h).len / 16; if (A32(2)) MEM32(A32(2)) = HS(h).started ? hle_ticks_ms() - HS(h).started : 0; RET(0, 3); }
static void a_volpan(void) { RET(0, 3); }
static void a_master(void) { RET(0, 2); }
static void a_gran(void) { RET(4, 1); }
static void a_cpu(void) { RET(0, 1); }
static void a_delay(void) { RET(0, 0); }
static void a_dsinfo(void) {                              // the DirectSound object behind Miles; Bink plays through it too
    static uint32_t ds; if (!ds) { uint32_t m = hle_scratch_mark(), p = hle_scratch(4), x[3] = { 0, p, 0 }; hle_call_guest(hle_resolve("DirectSoundCreate"), 3, x); ds = MEM32(p); hle_scratch_release(m); }
    if (A32(1)) MEM32(A32(1)) = ds; if (A32(2)) MEM32(A32(2)) = 0; RET(0, 3);
}
static void a_serve(void) { RET(0, 0); }
static void a_mem(void) { RETP(hle_alloc(A32(0)), 1); }
static void a_memfree(void) { if (A32(0)) hle_free(APTR(0)); RET(0, 1); }
static void b_open(void) { char t[300]; uint32_t n = A32(0); if (n > 0xFFFF && !(A32(1) & 0x800000)) snprintf(t, sizeof t, "%s", (char *)hle_ptr(n)); else snprintf(t, sizeof t, "(handle %X)", n); port_log("movie %s: skipped, Bink is not connected yet", t); RET(0, 2); }
static void b_0(void) { RET(0, 0); } static void b_1(void) { RET(0, 1); } static void b_2(void) { RET(1, 2); } static void b_3(void) { RET(0, 3); } static void b_7(void) { RET(0, 7); }
#define E(n, f) { n, f }
const win32hle_shim port_audio[] = {
    E("_AIL_startup@0", a_startup), E("_AIL_shutdown@0", a_shutdown), E("_AIL_set_redist_directory@4", a_set_redist), E("_AIL_open_digital_driver@16", a_open), E("_AIL_close_digital_driver@4", a_close),
    E("_AIL_set_preference@8", a_set_pref), E("_AIL_get_preference@4", a_get_pref), E("_AIL_allocate_sample_handle@4", a_alloc), E("_AIL_release_sample_handle@4", a_release), E("_AIL_init_sample@4", a_init),
    E("_AIL_set_named_sample_file@20", a_file), E("_AIL_start_sample@4", a_start), E("_AIL_end_sample@4", a_end), E("_AIL_sample_status@4", a_status), E("_AIL_set_sample_loop_count@8", a_loops),
    E("_AIL_set_sample_playback_rate@8", a_rate_set), E("_AIL_sample_playback_rate@4", a_rate), E("_AIL_sample_position@4", a_pos), E("_AIL_set_sample_position@8", a_pos_set), E("_AIL_sample_ms_position@12", a_ms),
    E("_AIL_set_sample_volume_pan@12", a_volpan), E("_AIL_set_digital_master_volume_level@8", a_master), E("_AIL_sample_granularity@4", a_gran), E("_AIL_digital_CPU_percent@4", a_cpu), E("_AIL_get_timer_highest_delay@0", a_delay),
    E("_AIL_get_DirectSound_info@12", a_dsinfo), E("_AIL_serve@0", a_serve), E("_AIL_mem_alloc_lock@4", a_mem), E("_AIL_mem_free_lock@4", a_memfree),
    E("_BinkOpen@8", b_open), E("_BinkClose@4", b_1), E("_BinkDoFrame@4", b_1), E("_BinkNextFrame@4", b_1), E("_BinkWait@4", b_1), E("_BinkPause@8", b_2), E("_BinkGoto@12", b_3), E("_BinkCopyToBuffer@28", b_7),
    E("_BinkOpenDirectSound@4", b_1), E("_BinkSetSoundSystem@8", b_2), E("_BinkDX9SurfaceType@4", b_1), E("_BinkSetPan@12", b_3), E("_BinkSetSoundTrack@8", b_2), E("_BinkSetVolume@12", b_3),
    { 0, 0 } };
