// Runs every scenario script through the interpreter with a made-up game: start, load and TICKS ticks.
// cc -o t tools/test_csharp.c port/csharp.c -Iport && ./t original/game/Data/Scenarios [script ...]
#include "csharp.h"
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const ENUMS[] = { "RunReason", "MessageCategory", "MessageDisplay", "BasicCohortType" };      // the numbers are placeholders: the test only needs them to differ
static char names[64][64]; static int nnames, verbose;
static int enumval(const char *t, const char *n, int32_t *out) {
    for (size_t i = 0; i < 4; i++) if (!strcmp(t, ENUMS[i])) { if (!n) return 1; int k = 0; while (k < nnames && strcmp(names[k], n)) k++; if (k == nnames) snprintf(names[nnames++], 64, "%s", n); *out = k; return 1; } return 0;
}
static int32_t value(const char *n) { int32_t v = 0; enumval("RunReason", n, &v); return v; }
typedef struct { cs_program *p; int32_t reason; uint32_t time; int done, razed, calls, sets, gets, msgs; cs_type *i32; unsigned seed; char seen[80][40], inv[64][80]; int nseen, ninv, cur, orders, wave; uint32_t until; } game;      // each arrival is a new wave of three cohorts that live for 80 seconds
static void note(game *g, const char *n) { int i = 0; while (i < g->nseen && strcmp(g->seen[i], n)) i++; if (i == g->nseen && i < 80) snprintf(g->seen[g->nseen++], 40, "%s", n); }
static const char *get(void *c, const char *n, cs_val *out) {
    game *g = c; note(g, n); g->gets++;
    if (!strcmp(n, "RunReason")) *out = cs_int(g->reason); else if (!strcmp(n, "GameTime")) *out = cs_uint(g->time); else if (!strcmp(n, "ScriptDone")) *out = cs_bool(g->done); else if (!strcmp(n, "BuildingsRazed")) *out = cs_int(g->razed);
    else if (!strcmp(n, "RunCohortID")) *out = cs_int(100 * g->wave + 1); else if (!strcmp(n, "RunInvasion")) *out = cs_string(g->p, g->inv[g->cur]); else return "no such property"; return NULL;
}
static const char *set(void *c, const char *n, cs_val v) { game *g = c; note(g, n); g->sets++; if (!strcmp(n, "ScriptDone")) { if (v.t != CV_BOOL) return "needs a bool"; g->done = (int)v.i; return NULL; } return "read-only"; }
static const char *call(void *c, const char *n, cs_val *a, int k, cs_val *ret) {
    game *g = c; note(g, n); g->calls++; (void)ret; g->seed = g->seed * 1103515245u + 12345; unsigned r = g->seed >> 16;
    if (!strcmp(n, "SendGameMessage")) { g->msgs++; if (k != 5) return "needs 5 arguments"; for (int i = 2; i < 5; i++) if (a[i].t != CV_STR) return "needs strings"; if (verbose) printf("    message %s\n", a[2].h->s); }
    else if (!strcmp(n, "GetActiveBuildings") || !strcmp(n, "GetTotalBuildings") || !strcmp(n, "GetInactiveBuildings")) a[1] = cs_uint(r % 4);
    else if (!strcmp(n, "GetResource")) { if (k > 1) a[k - 1] = cs_uint(r % 100); }
    else if (!strcmp(n, "CreateInvasion")) { if (k != 8 || a[0].t != CV_STR || a[2].t != CV_STR) return "bad arguments"; if (g->ninv < 64) snprintf(g->inv[g->ninv++], 80, "%s", a[0].h->s); }
    else if (!strcmp(n, "SetCohortOrders")) { if (a[1].t != CV_STR) return "needs a string"; g->orders++; }
    else if (!strcmp(n, "SetCohortTargets")) { if (a[1].t != CV_ARR || !a[1].h->n || a[1].h->v[0].t != CV_STR) return "needs strings"; }
    else if (!strcmp(n, "GetUIControlUsed") || !strcmp(n, "GetIsTradeRouteOpen")) a[k - 1] = cs_bool(r & 1);
    else if (!strcmp(n, "GetInvaderCohorts")) { cs_heap *h = cs_array(g->p, g->i32, 3); for (int i = 0; i < 3; i++) h->v[i] = cs_int(100 * g->wave + 1 + i); a[1] = (cs_val){ .t = CV_ARR, .h = h }; }
    else if (!strcmp(n, "GetEnemyCohortData")) { static const char *const T[] = { "ENEMY_GERM_HVY", "ENEMY_GAUL_CAV", "ENEMY_GERM_RAM", "ENEMY_PARTH_LT", "ENEMY_CARTH_CATAPULT", "ENEMY_GREEK_AUX" }; int c = (int)a[0].i; if (c / 100 != g->wave || g->time > g->until) return "no such cohort"; a[1] = cs_string(g->p, T[(c % 100 - 1 + g->wave) % 6]); a[2] = cs_int(0); }
    return NULL;
}
static int has(const char *n) {
    static const char *const K[] = { "ScriptDone", "RunReason", "RunCohortID", "RunInvasion", "GameTime", "BuildingsRazed", "SendGameMessage", "SetCohortOrders", "LockUIControl", "UnlockUIControl", "GetActiveBuildings", "SetCohortTargets", "SetGodEvents", "GetTotalBuildings", "SetWeatherActive", "SetPlagueEvents", "GetResource", "StopCurrentInvasions", "GetInvaderCohorts", "FlashUIControl", "GetEnemyCohortData", "SetFireCollapse", "GetUIControlUsed", "GetInactiveBuildings", "StopInvasion", "StartInvasion", "TriggerFireDamage", "GetIsTradeRouteOpen", "CreateTroopRequest", "AddTroopRequestCohort", "CreateInvasion", "AddCohortToInvasion", "SetRomeStandardRate", "TriggerDisasterEffect", "TriggerWeatherEffect" };
    for (size_t i = 0; i < sizeof K / sizeof *K; i++) if (!strcmp(n, K[i])) return 1; return 0;
}
static int by_name(const void *a, const void *b) { return strcmp(a, b); }

int main(int argc, char **argv) {
    const char *dir = argc > 1 ? argv[1] : "original/game/Data/Scenarios"; int ticks = getenv("TICKS") ? atoi(getenv("TICKS")) : 3000; verbose = getenv("VERBOSE") != NULL; static char files[200][80]; int n = 0, bad = 0;
    DIR *d = opendir(dir); if (!d) return perror(dir), 2; for (struct dirent *e; (e = readdir(d)); ) if (strstr(e->d_name, ".cs") && strcmp(e->d_name, "Tools.cs") && strcmp(e->d_name, "AssemblyInfo.cs")) snprintf(files[n++], 80, "%s", e->d_name); closedir(d); qsort(files, (size_t)n, 80, by_name);
    for (int i = 0; i < n; i++) {
        if (argc > 2) { int want = 0; for (int k = 2; k < argc; k++) want |= !strcmp(files[i], argv[k]); if (!want) continue; }
        char a[600], b[600], e[600] = ""; snprintf(a, sizeof a, "%s/Tools.cs", dir); snprintf(b, sizeof b, "%s/%s", dir, files[i]); const char *src[] = { a, b };
        game g = { .time = 0, .i32 = cs_prim(TY_I32), .seed = (unsigned)i }; cs_host h = { &g, call, get, set, enumval, has }; cs_program *p = cs_load(src, 2, &h, e, sizeof e); if (!p) { printf("%-24s %s\n", files[i], e); bad++; continue; } g.p = p;
        cs_class *c = cs_script_class(p, NULL); cs_heap *o = c ? cs_create(p, c, e, sizeof e) : NULL; if (!o) { printf("%-24s %s\n", files[i], c ? e : "no script class"); bad++; cs_free(p); continue; } cs_keep(p, o, 1); int t = 0, r = 0;
        int known = 0;                                                                              // TMilitaryAI.Update removes a lost cohort inside its loop: .NET throws there too, the game ignores it and the next tick goes on
#define RUN(what) (g.reason = value(what), cs_run(p, o, e, sizeof e) && !(strstr(e, "Tools.cs:1112: InvalidOperationException") && ++known))
        r = RUN("kOnLoadScenario"); if (!r) r = RUN("kOnBeginScenario");                           // the tutorials need both, in either order
        for (; !r && t < ticks; t++) { g.time += 1000; g.razed = t % 700 / 10; r = RUN("kTick"); if (!r && g.ninv && t % 100 == 60) { g.cur = t / 100 % g.ninv; g.wave++; g.until = g.time + 80000; r = RUN("kOnInvasionArrival"); } if (!r && g.ninv && t % 100 == 50) r = RUN("kOnCohortTargetDestroyed"); if (!r && t == ticks / 2) r = RUN("kOnLoadScenario"); if (!r && t % 500 == 400) r = RUN("kOnInvasionEnded"); if (t % 50 == 0) cs_collect(p); }
        char cn[200]; cs_full_name(c, cn, sizeof cn); printf("%-24s %-32s %5d ticks %6d calls %3d messages %3d invasions %4d orders %d cohorts removed%s%s%s\n", files[i], cn, t, g.calls, g.msgs, g.ninv, g.orders, known, g.done ? ", done" : "", r ? "  FAILED " : "", r ? e : ""); bad += !!r; if (verbose) { for (int k = 0; k < g.nseen; k++) printf(" %s", g.seen[k]); puts(""); } cs_free(p);
    }
    printf("%d scripts failed\n", bad); return bad != 0;
}
