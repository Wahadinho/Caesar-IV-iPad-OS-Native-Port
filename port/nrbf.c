// Script state as .NET's BinaryFormatter writes it ([MS-NRBF]). Reading goes through plain records first, so that a save made by another version of a script still loads what it can.
#include "nrbf.h"
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---- reading: bytes to records
typedef struct rec rec;
typedef struct { char k; int64_t i; double d; int ref; rec *o; } val;                // k: n null, i number, d double, b bool, r reference, o inline object or string
typedef struct { int bt, pt; } mtype;
typedef struct meta { int id, n, lib; char *name; char **names; mtype *types; struct meta *next; } meta;
struct rec { int id; char k; meta *m; char *s; val *v; int n, et, ept; cs_heap *h; rec *next; char done; };   // k: c class, s string, a array
typedef struct { const uint8_t *b, *e; meta *metas; rec *recs; struct { void **v; int n, cap; } mem; jmp_buf trap; char err[300]; cs_program *p; char lib[300]; } reader;
static _Noreturn void bad(reader *r, const char *f, ...) { va_list a; va_start(a, f); vsnprintf(r->err, sizeof r->err, f, a); va_end(a); longjmp(r->trap, 1); }
static void *get(reader *r, size_t n) { void *q = calloc(1, n ? n : 1); if (r->mem.n == r->mem.cap) r->mem.v = realloc(r->mem.v, (size_t)(r->mem.cap = r->mem.cap * 2 + 256) * sizeof(void *)); return r->mem.v[r->mem.n++] = q; }
static const uint8_t *take(reader *r, size_t n) { if ((size_t)(r->e - r->b) < n) bad(r, "the script data ends too early"); const uint8_t *q = r->b; r->b += n; return q; }
static int u8(reader *r) { return *take(r, 1); }
static int32_t i32(reader *r) { int32_t v; memcpy(&v, take(r, 4), 4); return v; }
static int len(reader *r, int each) { int32_t n = i32(r); if (n < 0 || (int64_t)n * each > 16 << 20) bad(r, "a count of %d in the script data", n); return n; }
static char *str(reader *r) { uint32_t n = 0; for (int s = 0; ; s += 7) { int c = u8(r); n |= (uint32_t)(c & 127) << s; if (!(c & 128)) break; if (s > 21) bad(r, "a bad string length"); } const uint8_t *q = take(r, n); char *c = get(r, n + 1); memcpy(c, q, n); return c; }
static val prim(reader *r, int t) {
    val v = { .k = 'i' };
    switch (t) {
    case 1: v.k = 'b'; v.i = u8(r) != 0; break; case 2: v.i = u8(r); break; case 10: v.i = (int8_t)u8(r); break; case 3: v.i = u8(r); break;
    case 7: { int16_t x; memcpy(&x, take(r, 2), 2); v.i = x; break; } case 14: { uint16_t x; memcpy(&x, take(r, 2), 2); v.i = x; break; } case 8: v.i = i32(r); break; case 15: v.i = (uint32_t)i32(r); break;
    case 9: case 12: case 13: case 16: memcpy(&v.i, take(r, 8), 8); break; case 6: v.k = 'd'; memcpy(&v.d, take(r, 8), 8); break; case 11: { float x; memcpy(&x, take(r, 4), 4); v.k = 'd'; v.d = x; break; } case 5: case 18: str(r); v.k = 'n'; break; default: bad(r, "primitive type %d", t);
    } return v;
}
static mtype more(reader *r, int bt) { mtype t = { bt, 0 }; if (bt == 0 || bt == 7) t.pt = u8(r); else if (bt == 3) str(r); else if (bt == 4) { str(r); i32(r); } else if (bt < 0 || bt > 7) bad(r, "member type %d", bt); return t; }
static rec *record(reader *r, int t, int *nulls);
static val item(reader *r, int *nulls) {                  // one member or element that isn't a plain number
    if (nulls && *nulls) { --*nulls; return (val){ .k = 'n' }; } int t = u8(r);
    if (t == 12) { i32(r); snprintf(r->lib, sizeof r->lib, "%s", str(r)); t = u8(r); }
    if (t == 10) return (val){ .k = 'n' }; if (t == 13 || t == 14) { int n = t == 13 ? u8(r) : i32(r); if (!nulls || n < 1) bad(r, "nulls outside an array"); *nulls = n - 1; return (val){ .k = 'n' }; }
    if (t == 8) return prim(r, u8(r)); if (t == 9) return (val){ .k = 'r', .ref = i32(r) }; return (val){ .k = 'o', .o = record(r, t, nulls) };
}
static void members(reader *r, rec *o) { meta *m = o->m; o->n = m->n; o->v = get(r, (size_t)m->n * sizeof(val)); for (int i = 0; i < m->n; i++) o->v[i] = m->types && m->types[i].bt == 0 ? prim(r, m->types[i].pt) : item(r, NULL); }
static rec *record(reader *r, int t, int *nulls) {
    (void)nulls; rec *o = get(r, sizeof *o); o->next = r->recs; r->recs = o;
    if (t == 1) { o->k = 'c'; o->id = i32(r); int m = i32(r); o->m = r->metas; while (o->m && o->m->id != m) o->m = o->m->next; if (!o->m) bad(r, "class %d isn't described", m); members(r, o); }
    else if (t >= 2 && t <= 5) {
        meta *m = get(r, sizeof *m); o->k = 'c'; o->m = m; m->id = o->id = i32(r); m->name = str(r); m->n = len(r, 8); m->names = get(r, (size_t)m->n * sizeof(char *)); for (int i = 0; i < m->n; i++) m->names[i] = str(r);
        if (t >= 4) { m->types = get(r, (size_t)m->n * sizeof(mtype)); for (int i = 0; i < m->n; i++) m->types[i].bt = u8(r); for (int i = 0; i < m->n; i++) m->types[i] = more(r, m->types[i].bt); } if (t == 5 || t == 2) m->lib = i32(r); m->next = r->metas; r->metas = m; members(r, o);
    }
    else if (t == 6) { o->k = 's'; o->id = i32(r); o->s = str(r); }
    else if (t == 7 || (t >= 15 && t <= 17)) {
        o->k = 'a'; o->id = i32(r); if (t == 7) { int shape = u8(r), rank = i32(r); if (shape > 1 || rank != 1) bad(r, "an array of %d dimensions", rank); } o->n = len(r, (int)sizeof(val)); int bt = t == 7 ? u8(r) : t == 15 ? 0 : t == 16 ? 2 : 1; mtype e = { bt, 0 }; if (t == 7) e = more(r, bt); else if (t == 15) e.pt = u8(r);
        o->et = e.bt; o->ept = e.pt; o->v = get(r, (size_t)o->n * sizeof(val)); int skip = 0; for (int i = 0; i < o->n; i++) o->v[i] = bt == 0 ? prim(r, e.pt) : item(r, &skip);
    }
    else bad(r, "record type %d", t); return o;
}
static rec *parse(reader *r) {
    int root = 0; if (u8(r) != 0) bad(r, "this isn't script data"); root = i32(r); i32(r); if (i32(r) != 1 || i32(r) != 0) bad(r, "an unknown version of script data");
    for (;;) { int t = u8(r); if (t == 11) break; if (t == 12) { i32(r); snprintf(r->lib, sizeof r->lib, "%s", str(r)); continue; } if (t == 10) continue; record(r, t, NULL); }
    for (rec *o = r->recs; o; o = o->next) if (o->id == root) return o; bad(r, "the script data has no root");
}
// ---- records to objects, led by the fields the script declares now
static rec *target(reader *r, val *v) { if (v->k == 'o') return v->o; if (v->k != 'r') return NULL; for (rec *o = r->recs; o; o = o->next) if (o->id == v->ref) return o; bad(r, "object %d is missing", v->ref); }
static val *member(rec *o, const char *n) { if (!o || o->k != 'c') return NULL; for (int i = 0; i < o->m->n; i++) if (!strcmp(o->m->names[i], n)) return &o->v[i]; return NULL; }
static cs_val obj(cs_heap *h) { cs_val v = { .t = h->t }; v.h = h; return v; }
static void fill(reader *r, rec *o, cs_class *c, cs_heap *h);
static cs_val convert(reader *r, val *v, cs_type *t) {
    cs_val d = cs_default(r->p, t); if (!v || v->k == 'n') return d;
    if (t->k >= TY_BOOL && t->k <= TY_F64) { if (v->k == 'o' || v->k == 'r') return d; if (t->k == TY_F64) d.d = v->k == 'd' ? v->d : (double)v->i; else if (t->k == TY_BOOL) d.i = v->i != 0; else { int64_t i = v->k == 'd' ? (int64_t)v->d : v->i; d.i = t->k == TY_I32 ? (int32_t)i : t->k == TY_U32 ? (uint32_t)i : i; } return d; }
    if (t->k == TY_ENUM || t->k == TY_HOSTENUM) { val *u = v->k == 'i' ? v : member(target(r, v), "value__"); if (u) d.i = d.t == CV_U32 ? (uint32_t)u->i : (int32_t)u->i; return d; }
    rec *o = target(r, v); if (!o) return d;
    if (t->k == TY_STR) { if (o->k != 's') return d; if (!o->h) o->h = cs_string(r->p, o->s).h; return obj(o->h); }
    if (t->k == TY_CLASS) {
        char full[300]; cs_full_name(t->cls, full, sizeof full); if (o->k != 'c' || strcmp(o->m->name, full)) bad(r, "%s where the script has %s", o->k == 'c' ? o->m->name : "another object", full);
        if (o->h) return obj(o->h); o->h = cs_blank(r->p, t->cls); fill(r, o, t->cls, o->h); return obj(o->h);
    }
    if (t->k == TY_ARRAY) { if (o->k != 'a') return d; if (o->h) return obj(o->h); o->h = cs_array(r->p, t->elem, o->n); for (int i = 0; i < o->n; i++) o->h->v[i] = convert(r, &o->v[i], t->elem); return obj(o->h); }
    if (t->k == TY_LIST) {
        if (o->k != 'c') return d; if (o->h) return obj(o->h); o->h = cs_list(r->p, t->elem); val *a = member(o, "_items"), *n = member(o, "_size"), *e = member(o, "_version"); rec *items = a ? target(r, a) : NULL; if (!items || !n || items->k != 'a' || n->i < 0 || n->i > items->n) bad(r, "a damaged list");
        cs_heap *h = o->h; h->cap = items->n; h->v = calloc((size_t)h->cap + 1, sizeof *h->v); h->n = (int)n->i; h->version = e ? (int)e->i : 0; for (int i = 0; i < h->n; i++) h->v[i] = convert(r, &items->v[i], t->elem); return obj(h);
    }
    if (t->k == TY_RANDOM) { if (o->h) return obj(o->h); o->h = cs_random(r->p, 0); val *x = member(o, "inext"), *y = member(o, "inextp"), *s = member(o, "SeedArray"); rec *a = s ? target(r, s) : NULL; if (!x || !y || !a || a->n != 56 || x->i < 0 || x->i > 55 || y->i < 0 || y->i > 55) bad(r, "a damaged random generator"); o->h->r.inext = (int32_t)x->i; o->h->r.inextp = (int32_t)y->i; for (int i = 0; i < 56; i++) o->h->r.seed[i] = (int32_t)a->v[i].i; return obj(o->h); }
    return d;                                             // the game itself, or a plain object: the script sets it again
}
static void fill(reader *r, rec *o, cs_class *c, cs_heap *h) { for (cs_field *f = c->fields; f; f = f->next) if (f->slot >= 0 && !f->nonser) h->v[f->slot] = convert(r, member(o, f->name), f->type); }
static void done(reader *r) { for (int i = 0; i < r->mem.n; i++) free(r->mem.v[i]); free(r->mem.v); }
cs_heap *nrbf_read(cs_program *p, const uint8_t *b, size_t n, char *assembly, size_t acap, char *err, size_t cap) {
    reader *r = calloc(1, sizeof *r); r->b = b; r->e = b + n; r->p = p; cs_heap *volatile h = NULL;
    if (!setjmp(r->trap)) { rec *o = parse(r); if (o->k != 'c') bad(r, "the root isn't a script"); cs_class *c = cs_find_class(p, o->m->name); if (!c) bad(r, "no class %s in the scripts", o->m->name); o->h = cs_blank(p, c); fill(r, o, c, o->h); h = o->h; if (assembly) snprintf(assembly, acap, "%s", r->lib); } else { snprintf(err, cap, "%s", r->err); h = NULL; }
    done(r); free(r); return h;
}
int nrbf_root_class(const uint8_t *b, size_t n, char *out, size_t cap) { reader *r = calloc(1, sizeof *r); r->b = b; r->e = b + n; volatile int ok = 0; if (!setjmp(r->trap)) { rec *o = parse(r); if (o->k == 'c') { snprintf(out, cap, "%s", o->m->name); ok = 1; } } done(r); free(r); return ok; }

// ---- writing, in the order .NET uses: an object's members, then the objects they refer to
typedef struct { uint8_t *b; size_t n, cap; cs_program *p; const char *lib; int libid, next; struct { const void *h; int id; } *ids; int nids, cids; struct { cs_heap *h; int id; cs_type *list; } *q; int nq, cq; struct { const void *key; char name[300]; int id; } *maps; int nmaps, cmaps; int nulls; } writer;
static void out(writer *w, const void *b, size_t n) { if (w->n + n > w->cap) w->b = realloc(w->b, w->cap = (w->cap + n) * 2); memcpy(w->b + w->n, b, n); w->n += n; }
static void o8(writer *w, int v) { uint8_t c = (uint8_t)v; out(w, &c, 1); }
static void o32(writer *w, int32_t v) { out(w, &v, 4); }
static void ostr(writer *w, const char *s) { size_t n = strlen(s); for (size_t k = n; ; k >>= 7) { o8(w, (int)(k & 127) | (k > 127 ? 128 : 0)); if (k < 128) break; } out(w, s, n); }
static void flush(writer *w) { int n = w->nulls; w->nulls = 0; if (!n) return; if (n == 1) o8(w, 10); else if (n < 256) o8(w, 13), o8(w, n); else o8(w, 14), o32(w, n); }
// like .NET, a number is used up on every look, also for an object that has one
static int id_of(writer *w, const void *h, int *fresh) { for (int i = 0; i < w->nids; i++) if (w->ids[i].h == h) { *fresh = 0; w->next++; return w->ids[i].id; } if (w->nids == w->cids) w->ids = realloc(w->ids, (size_t)(w->cids = w->cids * 2 + 128) * sizeof *w->ids); w->ids[w->nids].h = h; *fresh = 1; return w->ids[w->nids++].id = w->next++; }
static int pcode(cs_type *t) { return t->k == TY_BOOL ? 1 : t->k == TY_I32 || t->k == TY_HOSTENUM ? 8 : t->k == TY_U32 ? 15 : t->k == TY_I64 ? 9 : t->k == TY_F64 ? 6 : 0; }
static void type_name(writer *w, cs_type *t, char *b, size_t n) {
    char e[260]; *b = 0;
    if (t->k == TY_CLASS || t->k == TY_ENUM) cs_full_name(t->cls, b, n); else if (t->k == TY_RANDOM) snprintf(b, n, "System.Random"); else if (t->k == TY_ARRAY) { type_name(w, t->elem, e, sizeof e); snprintf(b, n, "%s[]", e); }
    else if (t->k == TY_LIST) { type_name(w, t->elem, e, sizeof e); int own = t->elem->k == TY_CLASS || t->elem->k == TY_ENUM; snprintf(b, n, "System.Collections.Generic.List`1[[%s, %s]]", e, own ? w->lib : "mscorlib, Version=2.0.0.0, Culture=neutral, PublicKeyToken=b77a5c561934e089"); }
    else snprintf(b, n, "System.%s", t->name);
}
static int btype(cs_type *t) { if (pcode(t)) return 0; if (t->k == TY_STR) return 1; if (t->k == TY_CLASS || t->k == TY_ENUM) return 4; if (t->k == TY_LIST || t->k == TY_RANDOM) return 3; if (t->k == TY_ARRAY) { if (pcode(t->elem)) return 7; if (t->elem->k == TY_STR) return 6; if (t->elem->k == TY_OBJECT) return 5; return t->elem->k == TY_LIST || t->elem->k == TY_RANDOM ? 3 : 4; } return 2; }
static void otype(writer *w, cs_type *t) { char b[600]; int k = btype(t); if (k == 0) o8(w, pcode(t)); else if (k == 7) o8(w, pcode(t->elem)); else if (k == 3 || k == 4) { type_name(w, t, b, sizeof b); ostr(w, b); if (k == 4) o32(w, w->libid); } }
static void oprim(writer *w, cs_val v, cs_type *t) { switch (t->k) { case TY_BOOL: o8(w, v.i != 0); break; case TY_F64: out(w, &v.d, 8); break; case TY_I64: out(w, &v.i, 8); break; default: o32(w, (int32_t)v.i); } }
static int described(writer *w, const void *key, const char *name, int id) { for (int i = 0; i < w->nmaps; i++) if (w->maps[i].key == key && !strcmp(w->maps[i].name, name)) { o8(w, 1); o32(w, id); o32(w, w->maps[i].id); return 1; } if (w->nmaps == w->cmaps) w->maps = realloc(w->maps, (size_t)(w->cmaps = w->cmaps * 2 + 32) * sizeof *w->maps); w->maps[w->nmaps].key = key; snprintf(w->maps[w->nmaps].name, sizeof w->maps[0].name, "%s", name); w->maps[w->nmaps++].id = id; return 0; }
static void oclass(writer *w, cs_heap *h, int id);
static void ovalue(writer *w, cs_val v, cs_type *t, int in_array) {
    if (!v.t || v.t == CV_HOST || v.t == CV_ITER) { if (in_array) w->nulls++; else o8(w, 10); return; } flush(w); int fresh, id;
    if (t->k == TY_ENUM) { char b[300]; cs_full_name(t->cls, b, sizeof b); id = -w->next++; int u = t->cls->under_u32 ? 15 : 8; if (!described(w, t->cls, b, id)) { o8(w, 5); o32(w, id); ostr(w, b); o32(w, 1); ostr(w, "value__"); o8(w, 0); o8(w, u); o32(w, w->libid); } o32(w, (int32_t)v.i); return; }
    if (v.t == CV_STR) { id = id_of(w, v.h, &fresh); if (fresh) { o8(w, 6); o32(w, id); ostr(w, v.h->s); } else { o8(w, 9); o32(w, id); } return; }
    if (v.t == CV_OBJ && v.h->cls->kind == 's') { oclass(w, v.h, -w->next++); return; }
    if (v.t < CV_STR) { o8(w, 8); int c = v.t == CV_BOOL ? 1 : v.t == CV_I32 ? 8 : v.t == CV_U32 ? 15 : v.t == CV_I64 ? 9 : 6; o8(w, c); if (c == 1) o8(w, (int)v.i); else if (c == 6) out(w, &v.d, 8); else if (c == 9) out(w, &v.i, 8); else o32(w, (int32_t)v.i); return; }
    id = id_of(w, v.h, &fresh); if (fresh) { if (w->nq == w->cq) w->q = realloc(w->q, (size_t)(w->cq = w->cq * 2 + 64) * sizeof *w->q); w->q[w->nq].h = v.h; w->q[w->nq].list = NULL; w->q[w->nq++].id = id; } o8(w, 9); o32(w, id);
}
static void oclass(writer *w, cs_heap *h, int id) {
    char b[300]; cs_full_name(h->cls, b, sizeof b); int n = 0; for (cs_field *f = h->cls->fields; f; f = f->next) n += f->slot >= 0 && !f->nonser;
#define EACH for (cs_field *f = h->cls->fields; f; f = f->next) if (f->slot >= 0 && !f->nonser)
    if (!described(w, h->cls, b, id)) { o8(w, 5); o32(w, id); ostr(w, b); o32(w, n); EACH ostr(w, f->name); EACH o8(w, btype(f->type)); EACH otype(w, f->type); o32(w, w->libid); }
    EACH { if (pcode(f->type)) oprim(w, h->v[f->slot], f->type); else ovalue(w, h->v[f->slot], f->type, 0); }
}
static void oarray(writer *w, cs_val *v, int n, int size, cs_type *e, int id) {          // n values, then nulls up to size
    if (pcode(e)) { o8(w, 15); o32(w, id); o32(w, size); o8(w, pcode(e)); cs_val zero = { 0 }; for (int i = 0; i < size; i++) oprim(w, i < n ? v[i] : zero, e); return; }
    if (e->k == TY_STR) o8(w, 17), o32(w, id), o32(w, size); else if (e->k == TY_OBJECT) o8(w, 16), o32(w, id), o32(w, size); else { o8(w, 7); o32(w, id); o8(w, e->k == TY_ARRAY); o32(w, 1); o32(w, size); o8(w, btype(e)); otype(w, e); }
    for (int i = 0; i < size; i++) ovalue(w, i < n ? v[i] : cs_default(w->p, e), e, 1); flush(w);
}
uint8_t *nrbf_write(cs_program *p, cs_heap *root, const char *lib, size_t *n) {
    static char items, seeds; writer W = { .p = p, .lib = lib, .next = 1 }, *w = &W; int fresh, id = id_of(w, root, &fresh); o8(w, 0); o32(w, id); o32(w, -1); o32(w, 1); o32(w, 0); w->libid = id_of(w, "", &fresh); o8(w, 12); o32(w, w->libid); ostr(w, lib); oclass(w, root, id);
    for (int i = 0; i < w->nq; i++) {
        cs_heap *h = w->q[i].h; id = w->q[i].id; if (w->q[i].list) { oarray(w, h->v, h->n, h->cap, w->q[i].list, id); continue; }
        if (h->t == CV_OBJ) oclass(w, h, id); else if (h->t == CV_ARR) oarray(w, h->v, h->n, h->n, h->elem, id);
        else if (h->t == CV_RANDOM) {
            if (!described(w, &seeds, "System.Random", id)) { o8(w, 4); o32(w, id); ostr(w, "System.Random"); o32(w, 3); ostr(w, "inext"); ostr(w, "inextp"); ostr(w, "SeedArray"); o8(w, 0); o8(w, 0); o8(w, 7); o8(w, 8); o8(w, 8); o8(w, 8); } o32(w, h->r.inext); o32(w, h->r.inextp);
            cs_heap *a = cs_array(p, cs_prim(TY_I32), 56); for (int k = 0; k < 56; k++) a->v[k] = cs_int(h->r.seed[k]); cs_type at = { TY_ARRAY, "[]", cs_prim(TY_I32), NULL }; ovalue(w, obj(a), &at, 0);
        }
        else if (h->t == CV_LIST) {
            char b[600]; cs_type lt = { TY_LIST, "List", h->elem, NULL }, at = { TY_ARRAY, "[]", h->elem, NULL }; type_name(w, &lt, b, sizeof b);
            if (!described(w, &items, b, id)) { o8(w, 4); o32(w, id); ostr(w, b); o32(w, 3); ostr(w, "_items"); ostr(w, "_size"); ostr(w, "_version"); o8(w, btype(&at)); o8(w, 0); o8(w, 0); otype(w, &at); o8(w, 8); o8(w, 8); }
            int a = id_of(w, (char *)h + 1, &fresh); if (fresh) { if (w->nq == w->cq) w->q = realloc(w->q, (size_t)(w->cq = w->cq * 2 + 64) * sizeof *w->q); w->q[w->nq].h = h; w->q[w->nq].list = h->elem; w->q[w->nq++].id = a; } o8(w, 9); o32(w, a); o32(w, h->n); o32(w, h->version);
        }
    }
    o8(w, 11); free(w->ids); free(w->q); free(w->maps); *n = w->n; return w->b;
}
