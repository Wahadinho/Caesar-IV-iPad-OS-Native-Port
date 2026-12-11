// Reads script states taken from saved games and writes them again: the bytes must be the same.
// cc -o t tools/test_nrbf.c port/nrbf.c port/csharp.c -Iport && ./t original/game/Data/Scenarios file.nrbf ...   (files: tools/save_script.py)
#include "nrbf.h"
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static const char *no(void *c, const char *n, cs_val *a, int k, cs_val *r) { (void)c; (void)n; (void)a; (void)k; (void)r; return "no game here"; }
static const char *no2(void *c, const char *n, cs_val *o) { (void)c; (void)n; (void)o; return "no game here"; }
static const char *no3(void *c, const char *n, cs_val v) { (void)c; (void)n; (void)v; return "no game here"; }
static int en(const char *t, const char *n, int32_t *o) { if (n) *o = 0; return !strcmp(t, "RunReason") || !strncmp(t, "Message", 7) || !strcmp(t, "BasicCohortType"); }
static int has(const char *n) { (void)n; return 1; }
int main(int c, char **v) {
    int bad = 0; for (int i = 2; i < c; i++) {
        FILE *f = fopen(v[i], "rb"); if (!f) return perror(v[i]), 2; static uint8_t b[1 << 20]; size_t n = fread(b, 1, sizeof b, f), m; fclose(f); char cls[200], e[600] = "", lib[300]; if (!nrbf_root_class(b, n, cls, sizeof cls)) { printf("%s: no script\n", v[i]); bad++; continue; }
        char tools[600], src[600] = ""; snprintf(tools, sizeof tools, "%s/Tools.cs", v[1]); DIR *d = opendir(v[1]); for (struct dirent *x; (x = readdir(d)); ) { char t[300] = "Scripts."; for (char *q = x->d_name, *o = t + 8; (*o = *q); q++) if (*q != ' ') o++; char *dot = strstr(t + 8, ".cs"); if (dot) *dot = 0; if (dot && !strcmp(t, cls)) snprintf(src, sizeof src, "%s/%s", v[1], x->d_name); } closedir(d);
        const char *files[] = { tools, src }; cs_host h = { NULL, no, no2, no3, en, has }; cs_program *p = cs_load(files, 2, &h, e, sizeof e); cs_heap *o = p ? nrbf_read(p, b, n, lib, sizeof lib, e, sizeof e) : NULL; if (!o) { printf("%s (%s): %s\n", v[i], cls, e); bad++; continue; }
        uint8_t *w = nrbf_write(p, o, lib, &m); size_t k = 0; while (k < n && k < m && b[k] == w[k]) k++; int same = n == m && k == n; printf("%-28s %zu bytes read, %zu written: %s", cls, n, m, same ? "identical\n" : ""); if (!same) { printf("differ at %zx\n", k); bad++; if (getenv("OUT")) { f = fopen(getenv("OUT"), "wb"); fwrite(w, 1, m, f); fclose(f); } } free(w); cs_free(p);
    }
    return bad != 0;
}
