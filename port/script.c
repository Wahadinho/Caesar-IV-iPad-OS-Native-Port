// The game's script server and the object through which scripts see the game. Both were .NET (ScriptServer.dll, RomeScriptInterfaces.dll);
// here csharp.c runs the scripts and nrbf.c stores their state. What each slot does was read from the game's own side (docs/playable-results.md).
#include <unistd.h>
#include "port.h"
#include "csharp.h"
#include "nrbf.h"

enum { S_FALSE_ = 1, E_FAIL_ = 0x80004005u, E_NOINTERFACE_ = 0x80004002u, COR_E_EXCEPTION_ = 0x80131500u };
static int is_iid(uint32_t at, const uint8_t *g) { return !memcmp(hle_ptr(at), g, 16); }
static const uint8_t IUNK[16] = { 0, 0, 0, 0, 0, 0, 0, 0, 0xC0, 0, 0, 0, 0, 0, 0, 0x46 }, IDISP[16] = { 0, 4, 2, 0, 0, 0, 0, 0, 0xC0, 0, 0, 0, 0, 0, 0, 0x46 };
static void todo(void) { port_unimplemented(g_cur_import); hle_fatal("%s is not written yet", g_cur_import); }

// ---- the game-query object: values the game sets before a script runs, and the game's own functions, reached through its event sink
#define CPC 8                                             // the object's other two interfaces live at these offsets
#define CP 12
enum { Q_done = 16, Q_reason = 20, Q_cohort = 24, Q_time = 28, Q_razed = 32, Q_killed = 36, Q_walls = 40, Q_flag = 44, Q_invasion = 48, Q_sink = 52, Q_size = 84 };       // sinks: 8
static uint32_t V_q, V_cpc, V_cp, query;                  // query: the object of the script that is running
#define Q(f) MEM32(A32(0) + Q_##f)
static const uint8_t IQUERY[16] = { 0xB7, 0x0A, 0x7E, 0x09, 0xA9, 0x84, 0x95, 0x46, 0x85, 0x78, 0xE6, 0x7D, 0x38, 0xCC, 0x9C, 0xBC }, ICPC[16] = { 0x84, 0xB2, 0x96, 0xB1, 0xB4, 0xBA, 0x1A, 0x10, 0xB6, 0x9C, 0, 0xAA, 0, 0x34, 0x1D, 0x07 },
    ICP[16] = { 0x86, 0xB2, 0x96, 0xB1, 0xB4, 0xBA, 0x1A, 0x10, 0xB6, 0x9C, 0, 0xAA, 0, 0x34, 0x1D, 0x07 }, IEVENTS[16] = { 0xA9, 0x12, 0x0C, 0x47, 0x51, 0xD7, 0xCD, 0x46, 0x91, 0xF9, 0x9F, 0xAA, 0xC9, 0x69, 0x23, 0xE4 };
static void guest_addref(uint32_t o) { hle_call_guest(MEM32(MEM32(o) + 4), 1, &o); }
static void guest_release(uint32_t o) { hle_call_guest(MEM32(MEM32(o) + 8), 1, &o); }
static void query_qi(uint32_t q) {
    uint32_t i = A32(1), o = is_iid(i, IUNK) || is_iid(i, IDISP) || is_iid(i, IQUERY) ? q : is_iid(i, ICPC) ? q + CPC : is_iid(i, ICP) ? q + CP : 0; MEM32(A32(2)) = o;
    if (o) MEM32(q + 4)++; else if (port_trace("script")) port_log("script: the query object has no interface %08X", MEM32(i)); RET(o ? 0 : E_NOINTERFACE_, 3);
}
static void query_release(uint32_t q) { uint32_t n = --MEM32(q + 4); if (!n) { for (int i = 0; i < 8; i++) if (MEM32(q + Q_sink + 4 * i)) guest_release(MEM32(q + Q_sink + 4 * i)); port_bstr_free(MEM32(q + Q_invasion)); if (query == q) query = 0; hle_com_free(q); } RET(n, 1); }
#define BASE(nm, off) static void nm##_QI(void) { query_qi(A32(0) - off); } static void nm##_AddRef(void) { RET(++MEM32(A32(0) - off + 4), 1); } static void nm##_Release(void) { query_release(A32(0) - off); }
BASE(q, 0) BASE(c, CPC) BASE(p, CP)
#define NUM(f) static void q_get_##f(void) { MEM32(A32(1)) = Q(f); RET(0, 2); } static void q_put_##f(void) { Q(f) = A32(1); RET(0, 2); }
#define FLAG(f) static void q_get_##f(void) { MEM16(A32(1)) = Q(f) ? 0xFFFF : 0; RET(0, 2); } static void q_put_##f(void) { Q(f) = (A32(1) & 0xFFFF) != 0; RET(0, 2); }
NUM(reason) NUM(cohort) NUM(time) NUM(razed) NUM(killed) NUM(walls) FLAG(done) FLAG(flag)
static void q_get_invasion(void) { MEM32(A32(1)) = port_bstr_copy(Q(invasion)); RET(0, 2); }
static void q_put_invasion(void) { port_bstr_free(Q(invasion)); Q(invasion) = port_bstr_copy(A32(1)); RET(0, 2); }
static void c_Enum(void) { RET(0x80004001u, 2); }
static void c_Find(void) { int ok = is_iid(A32(1), IEVENTS); MEM32(A32(2)) = ok ? A32(0) - CPC + CP : 0; if (ok) MEM32(A32(0) - CPC + 4)++; RET(ok ? 0 : 0x80040200u, 3); }       // CONNECT_E_NOCONNECTION
static void p_GetInterface(void) { memcpy(hle_ptr(A32(1)), IEVENTS, 16); RET(0, 2); }
static void p_GetContainer(void) { MEM32(A32(1)) = A32(0) - CP + CPC; MEM32(A32(0) - CP + 4)++; RET(0, 2); }
static void p_Advise(void) { uint32_t q = A32(0) - CP, s = A32(1), i = 0; while (i < 8 && MEM32(q + Q_sink + 4 * i)) i++; if (i == 8) { RET(0x80040201u, 3); return; } MEM32(q + Q_sink + 4 * i) = s; guest_addref(s); MEM32(A32(2)) = i + 1; RET(0, 3); }
static void p_Unadvise(void) { uint32_t q = A32(0) - CP, i = A32(1) - 1, s = i < 8 ? MEM32(q + Q_sink + 4 * i) : 0; if (s) { MEM32(q + Q_sink + 4 * i) = 0; guest_release(s); } RET(s ? 0 : 0x80040200u, 2); }
#define PROP(n, f) { "GameQuery.get_" n, q_get_##f }, { "GameQuery.put_" n, q_put_##f }
static const win32hle_shim T_q[] = { { "GameQuery.QueryInterface", q_QI }, { "GameQuery.AddRef", q_AddRef }, { "GameQuery.Release", q_Release }, { "GameQuery.GetTypeInfoCount", todo }, { "GameQuery.GetTypeInfo", todo }, { "GameQuery.GetIDsOfNames", todo }, { "GameQuery.Invoke", todo },
    PROP("ScriptDone", done), PROP("RunReason", reason), PROP("RunInvasion", invasion), PROP("RunCohortID", cohort), PROP("GameTime", time), PROP("BuildingsRazed", razed), PROP("CohortsKilled", killed), PROP("WallsRazed", walls), PROP("Flag", flag), { "GameQuery.(later slots)", todo }, { 0, 0 } };
static const win32hle_shim T_cpc[] = { { "GameQuery.cpc.QueryInterface", c_QI }, { "GameQuery.cpc.AddRef", c_AddRef }, { "GameQuery.cpc.Release", c_Release }, { "GameQuery.cpc.EnumConnectionPoints", c_Enum }, { "GameQuery.cpc.FindConnectionPoint", c_Find }, { 0, 0 } };
static const win32hle_shim T_cp[] = { { "GameQuery.cp.QueryInterface", p_QI }, { "GameQuery.cp.AddRef", p_AddRef }, { "GameQuery.cp.Release", p_Release }, { "GameQuery.cp.GetConnectionInterface", p_GetInterface }, { "GameQuery.cp.GetConnectionPointContainer", p_GetContainer }, { "GameQuery.cp.Advise", p_Advise },
    { "GameQuery.cp.Unadvise", p_Unadvise }, { "GameQuery.cp.EnumConnections", todo }, { 0, 0 } };
static uint32_t new_query(const uint8_t *iid, uint32_t *out) { (void)iid; if (!V_q) V_q = hle_com_vtable(T_q), V_cpc = hle_com_vtable(T_cpc), V_cp = hle_com_vtable(T_cp); uint32_t q = hle_com_new(V_q, Q_size); MEM32(q + CPC) = V_cpc; MEM32(q + CP) = V_cp; *out = q; return 0; }

// ---- what a script can call: the slot in the game's sink and the arguments. i number, b bool, s ref string, S ref string[]; out: U uint, J int, B bool, T string, A int[]
static const struct { const char *name; int slot; const char *sig; } CALLS[] = {
    { "CreateInvasion", 8, "sisiiiii" }, { "AddCohortToInvasion", 9, "ssiii" }, { "GetEnemyCohortData", 10, "iTJ" }, { "SetCohortOrders", 11, "is" }, { "SetCohortTargets", 12, "iS" }, { "StartInvasion", 13, "s" }, { "StopInvasion", 14, "sb" }, { "StopCurrentInvasions", 15, "" },
    { "GetInvaderCohorts", 16, "sA" }, { "CreateTroopRequest", 17, "iiiiiiiiiii" }, { "AddTroopRequestCohort", 18, "isi" }, { "GetActiveBuildings", 19, "iU" }, { "GetInactiveBuildings", 20, "iU" }, { "GetTotalBuildings", 21, "iU" }, { "GetResource", 26, "iU" }, { "GetUIControlUsed", 36, "iiB" },
    { "GetIsTradeRouteOpen", 40, "sB" }, { "LockUIControl", 44, "ii" }, { "UnlockUIControl", 45, "ii" }, { "FlashUIControl", 46, "iii" }, { "SendGameMessage", 53, "iisss" }, { "SetFireCollapse", 59, "b" }, { "SetGodEvents", 60, "b" }, { "SetWeatherActive", 61, "b" }, { "SetPlagueEvents", 62, "b" },
    { "TriggerDisasterEffect", 63, "i" }, { "TriggerWeatherEffect", 64, "i" }, { "TriggerFireDamage", 65, "iii" }, { "SetRomeStandardRate", 67, "bi" } };
typedef struct prog { cs_program *p; int refs, runs; char *name; } prog;         // the scripts compiled for one scenario
static cs_program *running;
static const char *h_call(void *ctx, const char *name, cs_val *a, int n, cs_val *ret) {
    (void)ctx; (void)ret; cs_program *p = running; size_t k = 0; while (k < sizeof CALLS / sizeof *CALLS && strcmp(CALLS[k].name, name)) k++; if (k == sizeof CALLS / sizeof *CALLS) return "the game has no such function"; const char *sig = CALLS[k].sig; if ((int)strlen(sig) != n) return "wrong number of arguments";
    uint32_t sink = 0; for (int i = 0; i < 8 && query && !sink; i++) sink = MEM32(query + Q_sink + 4 * i); if (!sink) return "the game isn't listening";
    uint32_t m = hle_va(hle_alloc(8 * 16)), g[17] = { sink }; const char *e = NULL;                                                  // 8 bytes of guest memory for each ref or out argument
    for (int i = 0; i < n; i++) {
        uint32_t at = m + 8 * i; g[i + 1] = at;
        switch (sig[i]) {
        case 'i': if (a[i].t < CV_I32 || a[i].t > CV_I64) e = "needs a number"; g[i + 1] = (uint32_t)a[i].i; break; case 'b': if (a[i].t != CV_BOOL) e = "needs a bool"; g[i + 1] = a[i].i ? 0xFFFF : 0; break;
        case 's': if (a[i].t == CV_STR) MEM32(at) = port_bstr(a[i].h->s); else if (a[i].t) e = "needs a string"; break;
        case 'S': if (a[i].t != CV_ARR) { e = "needs an array of strings"; break; } MEM32(at) = port_safearray(8, (uint32_t)a[i].h->n); for (int j = 0; j < a[i].h->n; j++) if (a[i].h->v[j].t == CV_STR) port_safearray_data(MEM32(at))[j] = port_bstr(a[i].h->v[j].h->s); break;
        }
    }
    uint32_t hr = e ? 0 : hle_call_guest(MEM32(MEM32(sink) + 4 * (uint32_t)CALLS[k].slot), n + 1, g); if (port_trace("script") && strcmp(name, "GetTotalBuildings")) { char b[500] = ""; size_t z = 0; for (int i = 0; i < n && z < 400; i++) z += (size_t)(a[i].t == CV_STR ? snprintf(b + z, sizeof b - z, " \"%.60s\"", a[i].h->s) : snprintf(b + z, sizeof b - z, " %lld", (long long)a[i].i)); port_log("script: %s%s -> %08X", name, b, hr); }
    for (int i = 0; i < n; i++) {
        uint32_t v = MEM32(m + 8 * i);
        switch (sig[i]) {
        case 's': port_bstr_free(v); break; case 'S': port_safearray_free(v); break; case 'U': a[i] = cs_uint(v); break; case 'J': a[i] = cs_int((int32_t)v); break; case 'B': a[i] = cs_bool((v & 0xFFFF) != 0); break;
        case 'T': { char b[600]; a[i] = (cs_val){ 0 }; if (v && !hr) a[i] = cs_string(p, port_utf8(v, b, sizeof b)); break; }      // the game has already freed this string (its own mistake, harmless on Windows): read it at once, don't free it again
        case 'A': { uint32_t c = v && !hr ? MEM32(v + 16) : 0; cs_heap *h = cs_array(p, cs_prim(TY_I32), (int)c); for (uint32_t j = 0; j < c; j++) h->v[j] = cs_int((int32_t)port_safearray_data(v)[j]); a[i] = (cs_val){ .t = CV_ARR }; a[i].h = h; if (v && !hr) port_safearray_free(v); break; }
        }
    }
    hle_free(hle_ptr(m)); static char why[60]; if (e) return e; if ((int32_t)hr < 0) { snprintf(why, sizeof why, "COMException %08X", hr); return why; } return NULL;
}
static const char *h_get(void *ctx, const char *n, cs_val *out) {
    (void)ctx; if (!query) return "no game";
    if (!strcmp(n, "RunReason")) *out = cs_int((int32_t)MEM32(query + Q_reason)); else if (!strcmp(n, "GameTime")) *out = cs_uint(MEM32(query + Q_time)); else if (!strcmp(n, "ScriptDone")) *out = cs_bool((int)MEM32(query + Q_done));
    else if (!strcmp(n, "BuildingsRazed")) *out = cs_int((int32_t)MEM32(query + Q_razed)); else if (!strcmp(n, "RunCohortID")) *out = cs_int((int32_t)MEM32(query + Q_cohort));
    else if (!strcmp(n, "RunInvasion")) { char b[600] = ""; uint32_t s = MEM32(query + Q_invasion); *out = cs_string(running, s ? port_utf8(s, b, sizeof b) : ""); } else return "the game has no such property"; return NULL;
}
static const char *h_set(void *ctx, const char *n, cs_val v) { (void)ctx; if (strcmp(n, "ScriptDone")) return "this can't be set"; if (v.t != CV_BOOL) return "needs a bool"; if (query) MEM32(query + Q_done) = (uint32_t)v.i; return NULL; }
static int h_has(const char *n) { static const char *const K[] = { "RunReason", "GameTime", "ScriptDone", "BuildingsRazed", "RunCohortID", "RunInvasion" }; for (size_t i = 0; i < 6; i++) if (!strcmp(n, K[i])) return 1; for (size_t i = 0; i < sizeof CALLS / sizeof *CALLS; i++) if (!strcmp(n, CALLS[i].name)) return 1; return 0; }
static int h_enum(const char *t, const char *n, int32_t *out) {
    static const struct { const char *t, *n; int v; } E[] = { { "RunReason", "kTick", 0 }, { "RunReason", "kOnBeginScenario", 1 }, { "RunReason", "kOnInvasionArrival", 2 }, { "RunReason", "kOnCohortTargetDestroyed", 3 }, { "RunReason", "kOnLoadScenario", 5 }, { "RunReason", "kOnInvasionEnded", 6 },
        { "MessageCategory", "kLocalEventMessage", 0 }, { "MessageDisplay", "kMessageDisplaySignificant", 2 }, { "MessageDisplay", "kMessageDisplayTutorial", 3 }, { "BasicCohortType", "", 0 } };
    for (size_t i = 0; i < sizeof E / sizeof *E; i++) if (!strcmp(t, E[i].t) && (!n || !strcmp(n, E[i].n))) { if (n) *out = E[i].v; return 1; } return 0;
}

// ---- a script the game holds: IScript is IDispatch plus Run(VARIANT)
typedef struct { uint32_t obj; prog *g; cs_heap *self; } script;
static script *live[64]; static uint32_t V_s; static prog *latest; static char folder[600], assembly[300] = "c4script, Version=0.0.0.0, Culture=neutral, PublicKeyToken=null";
static const uint8_t ISCRIPT[16] = { 0x90, 0x6D, 0x1E, 0x44, 0x6D, 0x52, 0x81, 0x4C, 0xB6, 0xBE, 0x5F, 0x57, 0x4F, 0x21, 0x6B, 0xF9 };
static void prog_drop(prog *g) { if (g && !--g->refs) { cs_free(g->p); free(g->name); free(g); } }
static script *script_of(uint32_t o) { for (int i = 0; i < 64; i++) if (live[i] && live[i]->obj == o) return live[i]; return NULL; }
static void i_QI(void) { int ok = is_iid(A32(1), IUNK) || is_iid(A32(1), IDISP) || is_iid(A32(1), ISCRIPT); MEM32(A32(2)) = ok ? A32(0) : 0; if (ok) MEM32(A32(0) + 4)++; RET(ok ? 0 : E_NOINTERFACE_, 3); }
static void i_AddRef(void) { RET(++MEM32(A32(0) + 4), 1); }
static void i_Release(void) { uint32_t o = A32(0), n = --MEM32(o + 4); if (!n) { for (int i = 0; i < 64; i++) if (live[i] && live[i]->obj == o) { cs_keep(live[i]->g->p, live[i]->self, 0); prog_drop(live[i]->g); free(live[i]); live[i] = NULL; } hle_com_free(o); } RET(n, 1); }
static void once(const char *what, const char *e) { static uint32_t seen[256]; static int n; uint32_t h = (uint32_t)cs_id(e); for (int i = 0; i < n; i++) if (seen[i] == h) return; if (n < 256) seen[n++] = h; port_log("script: %s stopped by an exception (shown once): %s", what, e); }
static void i_Run(void) {                                 // (this, VARIANT by value: the query object). The game can start a script from inside one
    script *s = script_of(A32(0)); uint32_t q = A32(3), was = query; cs_program *up = running; if (!s || !q || MEM32(q) != V_q) { RET(E_FAIL_, 5); return; } char e[600]; query = q; running = s->g->p; s->g->refs++; prog *g = s->g;
    int32_t why = (int32_t)MEM32(q + Q_reason); int r = cs_run(g->p, s->self, e, sizeof e); if (r) once(g->name, e); else if (port_trace("script") && why) port_log("script: %s ran, reason %d, time %u", g->name, why, MEM32(q + Q_time));
    query = was; running = up; if (!up && ++g->runs % 32 == 0) cs_collect(g->p); prog_drop(g); RET(r ? COR_E_EXCEPTION_ : 0, 5);
}
static const win32hle_shim T_s[] = { { "IScript.QueryInterface", i_QI }, { "IScript.AddRef", i_AddRef }, { "IScript.Release", i_Release }, { "IScript.GetTypeInfoCount", todo }, { "IScript.GetTypeInfo", todo }, { "IScript.GetIDsOfNames", todo }, { "IScript.Invoke", todo }, { "IScript.Run", i_Run }, { 0, 0 } };
static uint32_t wrap(prog *g, cs_heap *self) { int i = 0; while (i < 64 && live[i]) i++; if (i == 64) return 0; if (!V_s) V_s = hle_com_vtable(T_s); script *s = calloc(1, sizeof *s); s->obj = hle_com_new(V_s, 16); s->g = g; s->self = self; g->refs++; cs_keep(g->p, self, 1); live[i] = s; return s->obj; }

// ---- the script server: IDispatch plus EnableDebugging, SetScriptFolder, AddReferencedAssembly, ClearLoadedAssemblies, CreateScript, SaveScript, LoadScript
static uint32_t the;
static void s_QueryInterface(void) { MEM32(A32(2)) = A32(0); RET(0, 3); }
static void s_one(void) { RET(1, 1); }
static void s_EnableDebugging(void) { RET(0, 2); }
static void s_SetScriptFolder(void) { port_utf8(A32(1), folder, sizeof folder); size_t n = strlen(folder); while (n && (folder[n - 1] == '\\' || folder[n - 1] == '/')) folder[--n] = 0; if (port_trace("script")) port_log("script: folder %s", folder); RET(0, 2); }
static void s_AddReferencedAssembly(void) { RET(0, 2); }
static void s_Clear(void) { prog_drop(latest); latest = NULL; RET(0, 1); }
static void s_CreateScript(void) {                        // (this, SAFEARRAY(BSTR) files, BSTR class, IScript **out)
    uint32_t a = A32(1), n = a ? MEM32(a + 16) : 0; char cls[300], e[600] = "", g[900]; port_utf8(A32(2), cls, sizeof cls); static char host[16][1100]; const char *files[16]; MEM32(A32(3)) = 0; if (n > 16) n = 16;
    for (uint32_t i = 0; i < n; i++) { char f[300]; port_utf8(port_safearray_data(a)[i], f, sizeof f); snprintf(g, sizeof g, "%s%s%s", strchr(f, ':') ? "" : folder, strchr(f, ':') ? "" : "\\", f); if (!hle_host_path(g, host[i], sizeof host[i])) snprintf(host[i], sizeof host[i], "%s", g); files[i] = host[i]; }
    cs_host h = { NULL, h_call, h_get, h_set, h_enum, h_has }; cs_program *p = cs_load(files, (int)n, &h, e, sizeof e), *up = running; cs_class *c = p ? cs_find_class(p, cls) : NULL; if (p && !c && (c = cs_script_class(p, NULL))) port_log("script: no class %s, using %s", cls, files[n - 1]);
    running = p; cs_heap *o = c ? cs_create(p, c, e, sizeof e) : NULL; running = up; if (!o) { port_log("script: can't start %s: %s", cls, *e ? e : "no such class"); if (p) cs_free(p); RET(COR_E_EXCEPTION_, 4); return; }
    prog *q = calloc(1, sizeof *q); q->p = p; q->name = strdup(cls); q->refs = 1; prog_drop(latest); latest = q; MEM32(A32(3)) = wrap(q, o); port_log("script: %s is ready", cls); RET(0, 4);
}
static void s_SaveScript(void) {                          // (this, file handle, IScript *)
    int fd = hle_file_fd(A32(1)); script *s = script_of(A32(2)); size_t n = 0; uint8_t *b = fd >= 0 && s ? nrbf_write(s->g->p, s->self, assembly, &n) : NULL; size_t done = 0; while (b && done < n) { ssize_t k = write(fd, b + done, n - done); if (k <= 0) break; done += (size_t)k; }
    free(b); int ok = n && done == n; port_log(ok ? "script: saved, %zu bytes" : "script: saving FAILED (%zu bytes)", n); RET(ok ? 0 : E_FAIL_, 3);
}
static void s_LoadScript(void) {                          // (this, file handle, IScript **out)
    int fd = hle_file_fd(A32(1)); uint8_t *b = NULL; size_t n = 0; MEM32(A32(2)) = 0; for (ssize_t k = 1; fd >= 0 && k > 0 && n < 64 << 20; ) { b = realloc(b, n + 65536); k = read(fd, b + n, 65536); if (k > 0) n += (size_t)k; }
    char e[600] = "no script is loaded"; prog *g = latest; cs_heap *o = g && n ? nrbf_read(g->p, b, n, NULL, 0, e, sizeof e) : NULL; free(b); if (o) MEM32(A32(2)) = wrap(g, o); port_log("script: state of %s %s%s", g ? g->name : "?", o ? "loaded" : "NOT loaded: ", o ? "" : e); RET(o ? 0 : E_FAIL_, 3);
}
static const win32hle_shim T[] = { { "Script.QueryInterface", s_QueryInterface }, { "Script.AddRef", s_one }, { "Script.Release", s_one }, { "Script.GetTypeInfoCount", todo }, { "Script.GetTypeInfo", todo }, { "Script.GetIDsOfNames", todo }, { "Script.Invoke", todo },
    { "Script.EnableDebugging", s_EnableDebugging }, { "Script.SetScriptFolder", s_SetScriptFolder }, { "Script.AddReferencedAssembly", s_AddReferencedAssembly }, { "Script.ClearLoadedAssemblies", s_Clear }, { "Script.CreateScript", s_CreateScript }, { "Script.SaveScript", s_SaveScript }, { "Script.LoadScript", s_LoadScript }, { 0, 0 } };
static uint32_t create(const uint8_t *iid, uint32_t *out) { (void)iid; if (!the) the = hle_com_new(hle_com_vtable(T), 16); *out = the; return 0; }
void port_script_init(void) {
    static const uint8_t S[16] = { 0xFF, 0x4A, 0x22, 0x45, 0x11, 0xD8, 0xC2, 0x4F, 0xAD, 0xB2, 0x64, 0x5C, 0xEA, 0x44, 0x41, 0x35 }, G[16] = { 0x71, 0xEA, 0x4D, 0xEE, 0x59, 0x3E, 0x2B, 0x43, 0xAF, 0x58, 0x2B, 0x13, 0xE5, 0x3D, 0x4F, 0x90 };
    hle_com_register_class(S, create); hle_com_register_class(G, new_query);
}
