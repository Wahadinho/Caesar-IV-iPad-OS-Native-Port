// A small interpreter for the game's C# scenario scripts: lexer, parser, a pass that resolves names, and a tree walker.
#include "csharp.h"
#include <ctype.h>
#include <math.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { T_EOF, T_ID, T_INT, T_REAL, T_STRING, T_OP };
typedef struct { uint8_t k, uns; int line; const char *s; int64_t i; double d; } token;
typedef enum { N_LIT, N_ID, N_LOCAL, N_FIELD, N_TYPE, N_THIS, N_MEMBER, N_INDEX, N_CALL, N_NEW, N_NEWARR, N_INITARR, N_CAST, N_UN, N_BIN, N_ASSIGN, N_INCDEC, N_REF,
    N_BLOCK, N_DECL, N_EXPR, N_IF, N_WHILE, N_FOR, N_FOREACH, N_SWITCH, N_CASE, N_BREAK, N_CONTINUE, N_RETURN, N_TRY, N_THROW, N_EMPTY } nk;
struct cs_node { nk k; int line, op, slot; const char *name; cs_type *type; cs_node *a, *b, *c, *d, *next; cs_val v; cs_field *field; cs_class *cls; };
typedef struct param { const char *name; cs_type *type; int byref; struct param *next; } param;
struct cs_method { const char *name; cs_type *ret; param *params; int np, nslots, is_static, is_ctor; cs_node *body, *chain; cs_class *cls; cs_method *next; };

typedef struct chunk { struct chunk *next; } chunk;
typedef struct typeref { cs_type *t; cs_class *scope; int line; const char *file; struct typeref *next; } typeref;
typedef struct local { const char *name; cs_type *type; int slot; } local;
typedef struct frame { cs_heap *self; cs_val *v; cs_val **ref; cs_val ret; cs_method *m; struct frame *up; } frame;
struct cs_program {
    cs_host host; chunk *mem; struct { const char **s; size_t n, cap; } names; cs_class *classes; typeref *refs; cs_heap *heap; cs_heap *kept[64]; int nkept;
    token *tok; int nt, at; const char *file; cs_class *cur; cs_method *curm; local loc[256]; int nloc;
    jmp_buf *trap; char err[500]; frame *top; int depth;
};

// ---- memory, names, errors
static void *mem(cs_program *p, size_t n) { chunk *c = calloc(1, sizeof *c + n); c->next = p->mem; p->mem = c; return c + 1; }
static const char *name_of(cs_program *p, const char *s, size_t n) {
    for (size_t i = 0; i < p->names.n; i++) if (!strncmp(p->names.s[i], s, n) && !p->names.s[i][n]) return p->names.s[i];
    char *c = mem(p, n + 1); memcpy(c, s, n); if (p->names.n == p->names.cap) p->names.s = realloc(p->names.s, (p->names.cap = p->names.cap * 2 + 256) * sizeof *p->names.s); return p->names.s[p->names.n++] = c;
}
#define NAME(s) name_of(p, s, strlen(s))
static _Noreturn void fail(cs_program *p, int line, const char *f, ...) {
    va_list a; va_start(a, f); int n = snprintf(p->err, sizeof p->err, "%s:%d: ", p->file ? p->file : "?", line); vsnprintf(p->err + n, sizeof p->err - (size_t)n, f, a); va_end(a); longjmp(*p->trap, 1);
}

// ---- lexer
static void lex(cs_program *p, const char *s) {
    int line = 1, cap = 0; p->nt = p->at = 0; p->tok = NULL; if (!strncmp(s, "\xEF\xBB\xBF", 3)) s += 3;
    for (;;) {
        for (;;) {
            if (*s == '\n') line++, s++; else if (isspace((unsigned char)*s)) s++; else if (s[0] == '/' && s[1] == '/') while (*s && *s != '\n') s++;
            else if (s[0] == '/' && s[1] == '*') { for (s += 2; *s && !(s[0] == '*' && s[1] == '/'); s++) if (*s == '\n') line++; if (*s) s += 2; }
            else if (*s == '#') while (*s && *s != '\n') s++; else break;
        }
        if (p->nt == cap) p->tok = realloc(p->tok, (size_t)(cap = cap * 2 + 4096) * sizeof *p->tok);
        token *t = &p->tok[p->nt++]; memset(t, 0, sizeof *t); t->line = line; if (!*s) return;
        if (isalpha((unsigned char)*s) || *s == '_' || (*s == '@' && s[1] != '"')) { if (*s == '@') s++; const char *b = s; while (isalnum((unsigned char)*s) || *s == '_') s++; t->k = T_ID; t->s = name_of(p, b, (size_t)(s - b)); }
        else if (isdigit((unsigned char)*s) || (*s == '.' && isdigit((unsigned char)s[1]))) {
            char *e; t->k = T_INT; t->i = (int64_t)strtoull(s, &e, s[0] == '0' && (s[1] | 32) == 'x' ? 16 : 10);
            if (!(s[0] == '0' && (s[1] | 32) == 'x') && (*e == '.' || (*e | 32) == 'e' || (*e | 32) == 'f' || (*e | 32) == 'd')) { t->k = T_REAL; t->d = strtod(s, &e); if ((*e | 32) == 'f' || (*e | 32) == 'd') e++; }
            while ((*e | 32) == 'u' || (*e | 32) == 'l') { if ((*e | 32) == 'u') t->uns = 1; e++; } s = e;
        }
        else if (*s == '"' || (*s == '@' && s[1] == '"') || *s == '\'') {
            int raw = *s == '@'; if (raw) s++; char q = *s++, *o = malloc(strlen(s) + 1); size_t n = 0;
            while (*s && (*s != q || (raw && s[1] == q))) {
                if (*s == '\n') line++;
                if (raw && *s == q) { o[n++] = q; s += 2; }
                else if (*s == '\\' && !raw) { s++; char c = *s++; if (c == 'u') { int v = (int)strtol((char[]){ s[0], s[1], s[2], s[3], 0 }, NULL, 16); s += 4; if (v < 128) o[n++] = (char)v; else if (v < 2048) o[n++] = (char)(0xC0 | v >> 6), o[n++] = (char)(0x80 | (v & 63)); else o[n++] = (char)(0xE0 | v >> 12), o[n++] = (char)(0x80 | (v >> 6 & 63)), o[n++] = (char)(0x80 | (v & 63)); } else o[n++] = c == 'n' ? '\n' : c == 't' ? '\t' : c == 'r' ? '\r' : c == '0' ? 0 : c; }
                else o[n++] = *s++;
            }
            if (*s) s++; if (q == '\'') { t->k = T_INT; t->i = (unsigned char)o[0]; } else { t->k = T_STRING; o[n] = 0; t->s = name_of(p, o, n); } free(o);
        }
        else {
            static const char *const OPS[] = { "<<=", ">>=", "==", "!=", "<=", ">=", "&&", "||", "++", "--", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "<<" };
            size_t n = 1; for (size_t i = 0; i < sizeof OPS / sizeof *OPS; i++) if (!strncmp(s, OPS[i], strlen(OPS[i]))) { n = strlen(OPS[i]); break; } t->k = T_OP; t->s = name_of(p, s, n); s += n;
        }
    }
}

// ---- parser
static token *pk(cs_program *p) { return &p->tok[p->at]; }
static int is(cs_program *p, const char *s) { token *t = pk(p); return (t->k == T_OP || t->k == T_ID) && !strcmp(t->s, s); }
static int is_at(cs_program *p, int i, const char *s) { token *t = &p->tok[i < p->nt ? i : p->nt - 1]; return (t->k == T_OP || t->k == T_ID) && !strcmp(t->s, s); }
static int eat(cs_program *p, const char *s) { if (!is(p, s)) return 0; p->at++; return 1; }
static const char *show(token *t) { return t->k == T_EOF ? "the end of the file" : t->s ? t->s : "a number"; }
static void need(cs_program *p, const char *s) { if (!eat(p, s)) fail(p, pk(p)->line, "expected '%s' but found '%s'", s, show(pk(p))); }
static const char *ident(cs_program *p) { token *t = pk(p); if (t->k != T_ID) fail(p, t->line, "expected a name but found '%s'", show(t)); p->at++; return t->s; }
static cs_node *node(cs_program *p, nk k) { cs_node *n = mem(p, sizeof *n); n->k = k; n->line = pk(p)->line; return n; }
static cs_type PRIM[] = { { TY_VOID, "void", 0, 0 }, { TY_BOOL, "Boolean", 0, 0 }, { TY_I32, "Int32", 0, 0 }, { TY_U32, "UInt32", 0, 0 }, { TY_I64, "Int64", 0, 0 }, { TY_F64, "Double", 0, 0 }, { TY_STR, "String", 0, 0 }, { TY_OBJECT, "Object", 0, 0 } };
cs_type *cs_prim(ty_kind k) { for (size_t i = 0; i < sizeof PRIM / sizeof *PRIM; i++) if (PRIM[i].k == k) return &PRIM[i]; return &PRIM[7]; }
static int prim(const char *s) {
    static const struct { const char *n; int i; } K[] = { { "void", 0 }, { "bool", 1 }, { "Boolean", 1 }, { "int", 2 }, { "Int32", 2 }, { "uint", 3 }, { "UInt32", 3 }, { "long", 4 }, { "Int64", 4 }, { "double", 5 }, { "Double", 5 }, { "float", 5 }, { "string", 6 }, { "String", 6 }, { "object", 7 }, { "Object", 7 } };
    for (size_t i = 0; i < sizeof K / sizeof *K; i++) if (!strcmp(s, K[i].n)) return K[i].i; return -1;
}
static int keyword(const char *s) { static const char *const K[] = { "if", "else", "while", "for", "foreach", "switch", "case", "default", "break", "continue", "return", "new", "null", "true", "false", "this", "ref", "out", "in", "try", "catch", "finally", "throw", "is", "as", "const" }; for (size_t i = 0; i < sizeof K / sizeof *K; i++) if (!strcmp(s, K[i])) return 1; return 0; }
static cs_type *type_(cs_program *p) {                    // NULL, and the position unchanged, if there is no type here
    int at = p->at; token *t = pk(p); if (t->k != T_ID || keyword(t->s)) return NULL; p->at++; cs_type *r; int i = prim(t->s);
    if (i >= 0) r = &PRIM[i];
    else {
        char b[200]; int n = snprintf(b, sizeof b, "%s", t->s); cs_type *arg = NULL; const char *after = NULL;
        while (1) {
            if (is(p, ".") && p->tok[p->at + 1].k == T_ID) { p->at++; const char *s = ident(p); if (arg) after = s; else n += snprintf(b + n, sizeof b - (size_t)n, ".%s", s); }
            else if (is(p, "<") && !arg) { p->at++; arg = type_(p); if (!arg || !eat(p, ">")) { p->at = at; return NULL; } }
            else break;
        }
        if (i < 0 && !strncmp(b, "System.", 7) && prim(b + 7) >= 0) r = &PRIM[prim(b + 7)];
        else {
            r = mem(p, sizeof *r); r->name = NAME(b); r->k = TY_CLASS;
            if (arg) { if (strcmp(b, "List") && strcmp(b, "System.Collections.Generic.List")) fail(p, t->line, "the generic type %s is not supported", b); r->k = after ? TY_ITER : TY_LIST; r->elem = arg; }
            else if (!strcmp(b, "Random") || !strcmp(b, "System.Random")) r->k = TY_RANDOM;
            else { typeref *q = mem(p, sizeof *q); *q = (typeref){ r, p->cur, t->line, p->file, p->refs }; p->refs = q; }
        }
    }
    while (is(p, "[") && is_at(p, p->at + 1, "]")) { p->at += 2; cs_type *a = mem(p, sizeof *a); a->k = TY_ARRAY; a->elem = r; a->name = "[]"; r = a; }
    return r;
}
static cs_node *expr(cs_program *p); static cs_node *unary(cs_program *p); static cs_node *stmt(cs_program *p);
static cs_node *args(cs_program *p) {                     // after '('
    cs_node *h = NULL, **q = &h; if (eat(p, ")")) return NULL;
    do { cs_node *n; if (is(p, "ref") || is(p, "out")) { n = node(p, N_REF); n->op = is(p, "out"); p->at++; n->a = unary(p); } else n = expr(p); *q = n; q = &n->next; } while (eat(p, ",")); need(p, ")"); return h;
}
static cs_node *array_init(cs_program *p, cs_type *elem) { cs_node *n = node(p, N_INITARR), **q = &n->a; n->type = elem; need(p, "{"); while (!is(p, "}")) { cs_node *e = expr(p); *q = e; q = &e->next; if (!eat(p, ",")) break; } need(p, "}"); return n; }
static cs_node *primary(cs_program *p) {
    token *t = pk(p); cs_node *n;
    if (t->k == T_INT) { n = node(p, N_LIT); n->v.t = t->uns || t->i > INT32_MAX ? t->i > UINT32_MAX ? CV_I64 : CV_U32 : CV_I32; n->v.i = t->i; n->v.cst = 1; p->at++; }
    else if (t->k == T_REAL) { n = node(p, N_LIT); n->v.t = CV_F64; n->v.d = t->d; p->at++; }
    else if (t->k == T_STRING) { n = node(p, N_LIT); n->v.t = CV_STR; n->name = t->s; p->at++; }
    else if (eat(p, "(")) { n = expr(p); need(p, ")"); }
    else if (is(p, "true") || is(p, "false")) { n = node(p, N_LIT); n->v.t = CV_BOOL; n->v.i = is(p, "true"); p->at++; }
    else if (eat(p, "null")) n = node(p, N_LIT);
    else if (eat(p, "this")) n = node(p, N_THIS);
    else if (is(p, "new")) {
        n = node(p, N_NEW); p->at++; cs_type *y = type_(p); if (!y) fail(p, t->line, "expected a type after new");
        if (y->k == TY_ARRAY) n = array_init(p, y->elem);
        else if (is(p, "[")) { n->k = N_NEWARR; p->at++; n->a = expr(p); need(p, "]"); n->type = y; if (is(p, "{")) n = array_init(p, y); }
        else { need(p, "("); n->type = y; n->a = args(p); }
    }
    else if (t->k == T_ID && (!keyword(t->s))) { n = node(p, N_ID); n->name = t->s; p->at++; }
    else fail(p, t->line, "unexpected '%s'", show(t));
    for (;;) {
        if (is(p, ".")) { cs_node *m = node(p, N_MEMBER); p->at++; m->a = n; m->name = ident(p); n = m; }
        else if (is(p, "(")) { cs_node *m = node(p, N_CALL); p->at++; m->a = n; m->b = args(p); n = m; }
        else if (is(p, "[")) { cs_node *m = node(p, N_INDEX); p->at++; m->a = n; m->b = expr(p); need(p, "]"); n = m; }
        else if (is(p, "++") || is(p, "--")) { cs_node *m = node(p, N_INCDEC); m->op = is(p, "++") ? 1 : -1; m->slot = 1; p->at++; m->a = n; n = m; }
        else return n;
    }
}
static cs_node *unary(cs_program *p) {
    if (is(p, "!") || is(p, "-") || is(p, "+") || is(p, "~")) { cs_node *n = node(p, N_UN); n->op = pk(p)->s[0]; p->at++; n->a = unary(p); return n; }
    if (is(p, "++") || is(p, "--")) { cs_node *n = node(p, N_INCDEC); n->op = is(p, "++") ? 1 : -1; p->at++; n->a = unary(p); return n; }
    if (is(p, "(")) {                                    // a cast, if a type in brackets is followed by something that starts a value
        int at = p->at; typeref *r = p->refs; p->at++; int known = pk(p)->k == T_ID && prim(pk(p)->s) >= 0; cs_type *y = type_(p);
        if (y && eat(p, ")")) { token *t = pk(p); if (known || t->k == T_INT || t->k == T_REAL || t->k == T_STRING || is(p, "(") || is(p, "!") || is(p, "~") || (t->k == T_ID && strcmp(t->s, "is") && strcmp(t->s, "as"))) { cs_node *n = node(p, N_CAST); n->type = y; n->a = unary(p); return n; } }
        p->at = at; p->refs = r;
    }
    return primary(p);
}
static int prec(cs_program *p) {
    static const struct { const char *o; int n; } P[] = { { "||", 1 }, { "&&", 2 }, { "|", 3 }, { "^", 4 }, { "&", 5 }, { "==", 6 }, { "!=", 6 }, { "<", 7 }, { ">", 7 }, { "<=", 7 }, { ">=", 7 }, { "<<", 8 }, { "+", 9 }, { "-", 9 }, { "*", 10 }, { "/", 10 }, { "%", 10 } };
    if (pk(p)->k == T_OP) for (size_t i = 0; i < sizeof P / sizeof *P; i++) if (!strcmp(pk(p)->s, P[i].o)) return P[i].n; return 0;
}
enum { O_OR = 256, O_AND, O_EQ, O_NE, O_LE, O_GE, O_SHL };
static int opcode(const char *s) { return !strcmp(s, "||") ? O_OR : !strcmp(s, "&&") ? O_AND : !strcmp(s, "==") ? O_EQ : !strcmp(s, "!=") ? O_NE : !strcmp(s, "<=") ? O_LE : !strcmp(s, ">=") ? O_GE : !strcmp(s, "<<") ? O_SHL : s[0]; }
static cs_node *binary(cs_program *p, int min) { cs_node *l = unary(p); for (int q; (q = prec(p)) >= min && q; ) { cs_node *n = node(p, N_BIN); n->op = opcode(pk(p)->s); p->at++; n->a = l; n->b = binary(p, q + 1); l = n; } return l; }
static cs_node *expr(cs_program *p) {
    cs_node *l = binary(p, 1); token *t = pk(p); if (t->k != T_OP) return l; size_t z = strlen(t->s);
    if (!strcmp(t->s, "=") || (z == 2 && t->s[1] == '=' && strchr("+-*/%&|^", t->s[0]))) { cs_node *n = node(p, N_ASSIGN); n->op = z == 2 ? t->s[0] : 0; p->at++; n->a = l; n->b = expr(p); return n; }
    return l;
}
static int local_add(cs_program *p, const char *name, cs_type *t) {
    for (int i = p->nloc; i-- > 0; ) if (p->loc[i].name == name) fail(p, pk(p)->line, "the variable %s exists already", name); if (p->nloc == 256) fail(p, pk(p)->line, "too many variables");
    p->loc[p->nloc++] = (local){ name, t, p->curm->nslots }; return p->curm->nslots++;
}
static cs_node *decl(cs_program *p) {                     // a declaration, or NULL if there is none here
    int at = p->at; typeref *r = p->refs; int c = eat(p, "const"); cs_type *t = type_(p); if (!t || pk(p)->k != T_ID || keyword(pk(p)->s)) { if (c) fail(p, pk(p)->line, "expected a constant"); p->at = at; p->refs = r; return NULL; }
    cs_node *h = NULL, **q = &h; do { cs_node *n = node(p, N_DECL); n->type = t; n->name = ident(p); if (eat(p, "=")) n->a = is(p, "{") ? array_init(p, t->elem) : expr(p); n->slot = -1; n->op = c; *q = n; q = &n->next; } while (eat(p, ",")); return h;
}
static cs_node *simple(cs_program *p) { cs_node *n = decl(p); if (n) return n; cs_node *s = node(p, N_EXPR); s->a = expr(p); return s; }
static cs_node *block(cs_program *p) { cs_node *b = node(p, N_BLOCK), **q = &b->a; need(p, "{"); while (!is(p, "}")) { cs_node *s = stmt(p); *q = s; while (s->next) s = s->next; q = &s->next; } p->at++; return b; }
static cs_node *stmt(cs_program *p) {
    cs_node *n;
    if (is(p, "{")) return block(p);
    if (is(p, ";")) { n = node(p, N_EMPTY); p->at++; return n; }
    if (is(p, "if")) { n = node(p, N_IF); p->at++; need(p, "("); n->a = expr(p); need(p, ")"); n->b = stmt(p); if (eat(p, "else")) n->c = stmt(p); return n; }
    if (is(p, "while")) { n = node(p, N_WHILE); p->at++; need(p, "("); n->a = expr(p); need(p, ")"); n->b = stmt(p); return n; }
    if (is(p, "for")) { n = node(p, N_FOR); p->at++; need(p, "("); if (!is(p, ";")) n->a = simple(p); need(p, ";"); if (!is(p, ";")) n->b = expr(p); need(p, ";"); if (!is(p, ")")) { cs_node *e = node(p, N_EXPR); e->a = expr(p); n->c = e; } need(p, ")"); n->d = stmt(p); return n; }
    if (is(p, "foreach")) { n = node(p, N_FOREACH); p->at++; need(p, "("); n->type = type_(p); n->name = ident(p); need(p, "in"); n->a = expr(p); need(p, ")"); n->b = stmt(p); return n; }
    if (is(p, "switch")) {
        n = node(p, N_SWITCH); p->at++; need(p, "("); n->a = expr(p); need(p, ")"); need(p, "{"); cs_node **q = &n->b;
        while (!eat(p, "}")) {                           // one section: its labels, then its statements
            cs_node *s = node(p, N_CASE), **l = &s->a, **b = &s->b; if (!is(p, "case") && !is(p, "default")) fail(p, pk(p)->line, "expected case");
            while (is(p, "case") || is(p, "default")) { if (eat(p, "default")) s->op = 1; else { p->at++; *l = expr(p); l = &(*l)->next; } need(p, ":"); }
            while (!is(p, "case") && !is(p, "default") && !is(p, "}")) { cs_node *x = stmt(p); *b = x; while (x->next) x = x->next; b = &x->next; } *q = s; q = &s->next;
        }
        return n;
    }
    if (is(p, "break") || is(p, "continue")) { n = node(p, is(p, "break") ? N_BREAK : N_CONTINUE); p->at++; need(p, ";"); return n; }
    if (is(p, "return")) { n = node(p, N_RETURN); p->at++; if (!is(p, ";")) n->a = expr(p); need(p, ";"); return n; }
    if (is(p, "throw")) { n = node(p, N_THROW); p->at++; if (!is(p, ";")) n->a = expr(p); need(p, ";"); return n; }
    if (is(p, "try")) {
        n = node(p, N_TRY); p->at++; n->a = block(p);
        if (eat(p, "catch")) { if (eat(p, "(")) { typeref *r = p->refs; type_(p); p->refs = r; if (pk(p)->k == T_ID) n->name = ident(p); need(p, ")"); } n->b = block(p); }
        if (eat(p, "finally")) n->c = block(p); return n;
    }
    n = simple(p); need(p, ";"); return n;
}
static void attributes(cs_program *p, int *ser, int *nonser) { while (is(p, "[")) { int d = 0; do { if (is(p, "[")) d++; else if (is(p, "]")) d--; else if (ser && is(p, "Serializable")) *ser = 1; else if (nonser && is(p, "NonSerialized")) *nonser = 1; else if (pk(p)->k == T_EOF) fail(p, pk(p)->line, "unfinished attribute"); p->at++; } while (d); } }
static int modifiers(cs_program *p) { int f = 0; for (;;) { if (eat(p, "static")) f |= 1; else if (!eat(p, "public") && !eat(p, "private") && !eat(p, "protected") && !eat(p, "internal") && !eat(p, "readonly") && !eat(p, "sealed") && !eat(p, "virtual") && !eat(p, "override") && !eat(p, "partial")) return f; } }
static void class_(cs_program *p, const char *ns, int ser);
static void member(cs_program *p, cs_class *c) {
    int nonser = 0, ser = 0; attributes(p, &ser, &nonser); int at = p->at, st = modifiers(p); if (is(p, "class") || is(p, "struct") || is(p, "enum")) { p->at = at; class_(p, c->ns, ser); return; }
    int k = eat(p, "const"), line = pk(p)->line; cs_method *m = NULL; cs_type *t = NULL; const char *n;
    if (pk(p)->s == c->name && is_at(p, p->at + 1, "(")) { n = ident(p); m = mem(p, sizeof *m); m->is_ctor = 1; m->ret = &PRIM[0]; }
    else { t = type_(p); if (!t) fail(p, line, "expected a member of %s but found '%s'", c->name, show(pk(p))); n = ident(p); if (is(p, "(")) { m = mem(p, sizeof *m); m->ret = t; } else if (is(p, "{")) fail(p, line, "properties are not supported"); }
    if (m) {
        m->name = n; m->cls = c; m->is_static = st; p->curm = m; p->nloc = 0; need(p, "("); param **q = &m->params;
        if (!eat(p, ")")) { do { param *a = mem(p, sizeof *a); attributes(p, NULL, NULL); a->byref = eat(p, "ref") || eat(p, "out"); a->type = type_(p); if (!a->type) fail(p, line, "expected a parameter type"); a->name = ident(p); m->np++; *q = a; q = &a->next; } while (eat(p, ",")); need(p, ")"); }
        if (m->is_ctor && eat(p, ":")) { int th = is(p, "this"); if (!th && !is(p, "base")) fail(p, line, "expected this or base"); p->at++; need(p, "("); cs_node *x = node(p, N_CALL); x->b = args(p); if (th) m->chain = x; }
        m->body = block(p); cs_method **e = &c->methods; while (*e) { if ((*e)->name == n && (*e)->np == m->np) fail(p, line, "two versions of %s with %d parameters", n, m->np); e = &(*e)->next; } *e = m; return;
    }
    for (;;) {
        cs_field *f = mem(p, sizeof *f); f->name = n; f->type = t; f->is_static = st || k; f->is_const = k; f->nonser = nonser; f->slot = f->is_static ? -1 : c->nslots++; if (eat(p, "=")) f->init = is(p, "{") ? array_init(p, t->elem) : expr(p);
        cs_field **e = &c->fields; while (*e) { if ((*e)->name == n) fail(p, line, "%s is declared twice", n); e = &(*e)->next; } *e = f; if (!eat(p, ",")) break; n = ident(p);
    }
    need(p, ";");
}
static void class_(cs_program *p, const char *ns, int ser) {
    modifiers(p); cs_class *c = mem(p, sizeof *c), *was = p->cur; c->kind = pk(p)->s[0]; p->at++; c->name = ident(p); c->ns = ns; c->outer = was; c->file = p->file; c->serializable = (uint8_t)ser; p->cur = c; cs_class **q = &p->classes; while (*q) q = &(*q)->next; *q = c;
    if (eat(p, ":")) { do { if (is(p, "uint")) { c->under_u32 = 1; p->at++; } else { char b[100] = ""; do { strlcat(b, ident(p), sizeof b); if (is(p, ".")) strlcat(b, ".", sizeof b); } while (eat(p, ".")); if (!strcmp(b, "ScriptServer.IScript") || !strcmp(b, "IScript")) c->script = 1; else if (c->kind != 'e') fail(p, pk(p)->line, "the base class %s is not supported", b); } } while (eat(p, ",")); }
    need(p, "{");
    if (c->kind == 'e') { cs_enumval **e = &c->vals; while (!is(p, "}")) { cs_enumval *v = mem(p, sizeof *v); v->name = ident(p); if (eat(p, "=")) v->init = expr(p); *e = v; e = &v->next; if (!eat(p, ",")) break; } need(p, "}"); }
    else { while (!is(p, "}")) member(p, c); p->at++; } eat(p, ";"); p->cur = was;
}
static void unit(cs_program *p, const char *ns) {
    while (pk(p)->k != T_EOF && !is(p, "}")) {
        if (eat(p, "using")) { while (!eat(p, ";")) p->at++; continue; }
        if (eat(p, "namespace")) { char b[100] = ""; do { strlcat(b, ident(p), sizeof b); if (is(p, ".")) strlcat(b, ".", sizeof b); } while (eat(p, ".")); need(p, "{"); unit(p, NAME(b)); need(p, "}"); continue; }
        int ser = 0; attributes(p, &ser, NULL); if (pk(p)->k == T_EOF) return; int at = p->at; modifiers(p); if (!is(p, "class") && !is(p, "struct") && !is(p, "enum")) fail(p, pk(p)->line, "unexpected '%s'", show(pk(p))); p->at = at; class_(p, ns, ser);
    }
}

// ---- names
static cs_class *inner(cs_program *p, cs_class *outer, const char *n, size_t z) { for (cs_class *c = p->classes; c; c = c->next) if (c->outer == outer && strlen(c->name) == z && !strncmp(c->name, n, z)) return c; return NULL; }
static cs_class *class_named(cs_program *p, cs_class *from, const char *n) {           // "A.B" as seen from inside a class
    size_t z = strcspn(n, "."); cs_class *c = NULL; for (cs_class *s = from; s && !c; s = s->outer) { if (strlen(s->name) == z && !strncmp(s->name, n, z)) c = s; else c = inner(p, s, n, z); } if (!c) c = inner(p, NULL, n, z);
    if (!c && !strncmp(n, "Scripts.", 8)) return class_named(p, NULL, n + 8); while (c && n[z]) { n += z + 1; z = strcspn(n, "."); c = inner(p, c, n, z); } return c;
}
static int host_type(const char *n) { return !strcmp(n, "IGameQueryInterface") || !strcmp(n, "RomeScriptInterfaces.IGameQueryInterface"); }
static void resolve_types(cs_program *p) {
    for (typeref *r = p->refs; r; r = r->next) { cs_class *c = class_named(p, r->scope, r->t->name); if (c) { r->t->cls = c; r->t->k = c->kind == 'e' ? TY_ENUM : TY_CLASS; } else if (host_type(r->t->name)) r->t->k = TY_HOST; else if (p->host.enumval(r->t->name, NULL, NULL)) r->t->k = TY_HOSTENUM; else { p->file = r->file; fail(p, r->line, "unknown type %s", r->t->name); } }
}
static cs_field *field_named(cs_class *c, const char *n) { for (cs_field *f = c ? c->fields : NULL; f; f = f->next) if (f->name == n) return f; return NULL; }
static cs_method *method_named(cs_class *c, const char *n, int np) { for (cs_method *m = c ? c->methods : NULL; m; m = m->next) if (m->name == n && (np < 0 || m->np == np) && !m->is_ctor) return m; return NULL; }
static int count(cs_node *n) { int k = 0; for (; n; n = n->next) k++; return k; }
static void link(cs_program *p, cs_node *n) {             // locals to slots, names to fields and types; unknown names fail here, not when a city has been running for an hour
    for (; n; n = n->next) {
        int keep = p->nloc;
        switch (n->k) {
        case N_ID: {
            int i = p->nloc; while (i-- > 0) if (p->loc[i].name == n->name) break; if (i >= 0) { n->k = N_LOCAL; n->slot = p->loc[i].slot; n->type = p->loc[i].type; break; }
            cs_field *f = NULL; cs_class *c = p->cur; while (c && !(f = field_named(c, n->name))) c = c->outer; if (f) { if (!f->is_static && c != p->cur) fail(p, n->line, "%s belongs to another object", n->name); n->k = N_FIELD; n->field = f; n->cls = c; break; }
            if ((c = class_named(p, p->cur, n->name))) { n->k = N_TYPE; n->cls = c; break; } n->k = N_TYPE; n->cls = NULL; break;      // a type of the host, checked where it is used
        }
        case N_MEMBER: {
            link(p, n->a); if (n->a->k != N_TYPE) { cs_type *t = n->a->k == N_LOCAL ? n->a->type : n->a->k == N_FIELD ? n->a->field->type : NULL; if (t && t->k == TY_HOST && !p->host.has(n->name)) fail(p, n->line, "the game has no %s", n->name); break; }
            if (n->a->cls) {
                cs_class *c = n->a->cls; cs_field *f = field_named(c, n->name); if (f) { if (!f->is_static) fail(p, n->line, "%s.%s needs an object", c->name, n->name); n->k = N_FIELD; n->field = f; n->cls = c; break; }
                if (c->kind == 'e') { for (cs_enumval *e = c->vals; e; e = e->next) if (e->name == n->name) { n->cls = c; n->slot = -2; goto next; } } cs_class *i = inner(p, c, n->name, strlen(n->name)); if (i) { n->k = N_TYPE; n->cls = i; break; } if (method_named(c, n->name, -1)) break; fail(p, n->line, "%s has no %s", c->name, n->name);
            }
            int32_t v; if (p->host.enumval(n->a->name, n->name, &v)) { n->k = N_LIT; n->v = cs_int(v); n->v.cst = 1; break; }
            char b[200]; snprintf(b, sizeof b, "%s.%s", n->a->name, n->name); if (!strcmp(b, "IDMaker.FromString")) break; if (!strcmp(n->a->name, "System") || !strcmp(n->a->name, "Scripts")) { n->k = N_TYPE; n->cls = class_named(p, p->cur, n->name); n->name = n->cls ? n->name : NAME(b); break; } fail(p, n->line, "unknown name %s", b);
        }
        case N_CALL:
            link(p, n->b); if (!n->a) break; if (n->a->k == N_ID) { cs_class *c = p->cur; while (c && !method_named(c, n->a->name, count(n->b))) c = c->outer; if (!c) fail(p, n->line, "unknown function %s with %d arguments", n->a->name, count(n->b)); n->cls = c; n->name = n->a->name; n->a = NULL; break; }
            if (n->a->k != N_MEMBER) fail(p, n->line, "this can't be called"); link(p, n->a->a); if (n->a->a->k == N_TYPE) { cs_node *m = n->a; link(p, m); if (n->a->a->cls && !method_named(n->a->a->cls, m->name, count(n->b))) fail(p, n->line, "%s has no %s with %d arguments", n->a->a->cls->name, m->name, count(n->b)); } break;
        case N_DECL: link(p, n->a); n->slot = local_add(p, n->name, n->type); continue;           // stays visible in the rest of the block
        case N_BLOCK: link(p, n->a); break;
        case N_FOREACH: link(p, n->a); n->slot = local_add(p, n->name, n->type); link(p, n->b); break;
        case N_SWITCH: link(p, n->a); for (cs_node *s = n->b; s; s = s->next) { link(p, s->a); link(p, s->b); } break;   // the sections share one scope
        case N_FOR: link(p, n->a); link(p, n->b); link(p, n->c); link(p, n->d); break;
        case N_TRY: link(p, n->a); p->nloc = keep; link(p, n->b); link(p, n->c); break;
        case N_IF: link(p, n->a); link(p, n->b); p->nloc = keep; link(p, n->c); break;
        default: link(p, n->a); link(p, n->b); link(p, n->c); link(p, n->d); if (n->k == N_REF && n->a->k != N_LOCAL && n->a->k != N_FIELD && n->a->k != N_MEMBER && n->a->k != N_INDEX) fail(p, n->line, "ref needs a variable"); break;
        }
        if (n->k == N_BLOCK || n->k == N_FOREACH || n->k == N_SWITCH || n->k == N_FOR || n->k == N_WHILE || n->k == N_TRY || n->k == N_IF) p->nloc = keep;
        next:;
    }
}
static void link_all(cs_program *p) {
    for (cs_class *c = p->classes; c; c = c->next) {
        p->cur = c; p->file = c->file; static cs_method init; init = (cs_method){ .cls = c }; p->curm = &init; p->nloc = 0;
        for (cs_field *f = c->fields; f; f = f->next) link(p, f->init); for (cs_enumval *e = c->vals; e; e = e->next) link(p, e->init);
        for (cs_method *m = c->methods; m; m = m->next) { p->curm = m; p->nloc = 0; for (param *a = m->params; a; a = a->next) local_add(p, a->name, a->type); if (m->chain) link(p, m->chain->b); link(p, m->body); }
    }
    p->cur = NULL; p->curm = NULL;
}

// ---- values
cs_val cs_int(int32_t v) { return (cs_val){ .t = CV_I32, .i = v }; }
cs_val cs_uint(uint32_t v) { return (cs_val){ .t = CV_U32, .i = v }; }
cs_val cs_bool(int v) { return (cs_val){ .t = CV_BOOL, .i = !!v }; }
static cs_heap *alloc(cs_program *p, int t) { cs_heap *h = calloc(1, sizeof *h); h->t = (uint8_t)t; h->next = p->heap; p->heap = h; return h; }
static cs_val of(cs_heap *h) { return h ? (cs_val){ .t = h->t, .h = h } : (cs_val){ 0 }; }
cs_val cs_string(cs_program *p, const char *s) { cs_heap *h = alloc(p, CV_STR); h->s = strdup(s); h->n = (int)strlen(s); return of(h); }
cs_val cs_default(cs_program *p, cs_type *t) {
    switch (t->k) { case TY_BOOL: return cs_bool(0); case TY_I32: case TY_HOSTENUM: return cs_int(0); case TY_U32: return cs_uint(0); case TY_I64: return (cs_val){ .t = CV_I64 }; case TY_F64: return (cs_val){ .t = CV_F64 };
    case TY_ENUM: return t->cls->under_u32 ? cs_uint(0) : cs_int(0); case TY_CLASS: return t->cls->kind == 's' ? of(cs_blank(p, t->cls)) : (cs_val){ 0 }; default: return (cs_val){ 0 }; }
}
cs_heap *cs_blank(cs_program *p, cs_class *c) { cs_heap *h = alloc(p, CV_OBJ); h->cls = c; h->n = c->nslots; h->v = calloc((size_t)c->nslots + 1, sizeof *h->v); for (cs_field *f = c->fields; f; f = f->next) if (f->slot >= 0) h->v[f->slot] = cs_default(p, f->type); return h; }
cs_heap *cs_array(cs_program *p, cs_type *e, int n) { cs_heap *h = alloc(p, CV_ARR); h->elem = e; h->n = h->cap = n; h->v = calloc((size_t)n + 1, sizeof *h->v); for (int i = 0; i < n; i++) h->v[i] = cs_default(p, e); return h; }
cs_heap *cs_list(cs_program *p, cs_type *e) { cs_heap *h = alloc(p, CV_LIST); h->elem = e; return h; }
void cs_list_add(cs_heap *l, cs_val v) { if (l->n == l->cap) l->v = realloc(l->v, (size_t)(l->cap = l->cap ? l->cap * 2 : 4) * sizeof *l->v); l->v[l->n++] = v; l->version++; }
cs_heap *cs_random(cs_program *p, int32_t seed) {         // .NET's generator (Knuth's subtractive one), so that scripts get the same numbers
    cs_heap *h = alloc(p, CV_RANDOM); int32_t *S = h->r.seed, mj = 161803398 - abs(seed == INT32_MIN ? INT32_MAX : seed), mk = 1; S[55] = mj;
    for (int i = 1; i < 55; i++) { int ii = 21 * i % 55; S[ii] = mk; mk = (int32_t)((uint32_t)mj - (uint32_t)mk); if (mk < 0) mk += INT32_MAX; mj = S[ii]; }
    for (int k = 1; k < 5; k++) for (int i = 1; i < 56; i++) { S[i] = (int32_t)((uint32_t)S[i] - (uint32_t)S[1 + (i + 30) % 55]); if (S[i] < 0) S[i] += INT32_MAX; } h->r.inext = 0; h->r.inextp = 21; return h;
}
static double sample(cs_heap *h) { int a = h->r.inext + 1, b = h->r.inextp + 1; if (a >= 56) a = 1; if (b >= 56) b = 1; int32_t v = (int32_t)((uint32_t)h->r.seed[a] - (uint32_t)h->r.seed[b]); if (v == INT32_MAX) v--; if (v < 0) v += INT32_MAX; h->r.seed[a] = v; h->r.inext = a; h->r.inextp = b; return v * (1.0 / INT32_MAX); }
int32_t cs_id(const char *s) { uint32_t h = 0x811C9DC5u; for (; *s; s++) h = h * 0x01000193u ^ (uint32_t)(uint8_t)tolower((unsigned char)*s); return (int32_t)h; }
static int isnum(cs_val v) { return v.t >= CV_I32 && v.t <= CV_F64; }
static cs_val coerce(cs_program *p, cs_val v, cs_type *t, int line) {                   // for an assignment or a cast to t
    double d = v.t == CV_F64 ? v.d : (double)v.i; int64_t i = v.t == CV_F64 ? (isfinite(v.d) && fabs(v.d) < 9e18 ? (int64_t)v.d : INT64_MIN) : v.i; v.cst = 0;
    switch (t->k) {
    case TY_I32: case TY_HOSTENUM: if (isnum(v)) return cs_int((int32_t)i); break; case TY_U32: if (isnum(v)) return cs_uint((uint32_t)i); break; case TY_I64: if (isnum(v)) return (cs_val){ .t = CV_I64, .i = i }; break; case TY_F64: if (isnum(v)) return (cs_val){ .t = CV_F64, .d = d }; break;
    case TY_ENUM: if (isnum(v)) return t->cls->under_u32 ? cs_uint((uint32_t)i) : cs_int((int32_t)i); break; case TY_BOOL: if (v.t == CV_BOOL) return v; break; case TY_STR: if (v.t == CV_STR || !v.t) return v; break; case TY_OBJECT: return v;
    case TY_CLASS: if (!v.t && t->cls->kind != 's') return v; if (v.t == CV_OBJ && v.h->cls == t->cls) { if (t->cls->kind != 's') return v; cs_heap *h = alloc(p, CV_OBJ); h->cls = t->cls; h->n = v.h->n; h->v = calloc((size_t)h->n + 1, sizeof *h->v); memcpy(h->v, v.h->v, (size_t)h->n * sizeof *h->v); return of(h); } break;   // structs are copied
    case TY_ARRAY: if (v.t == CV_ARR || !v.t) return v; break; case TY_LIST: if (v.t == CV_LIST || !v.t) return v; break; case TY_ITER: if (v.t == CV_ITER) return v; break; case TY_RANDOM: if (v.t == CV_RANDOM || !v.t) return v; break; case TY_HOST: if (v.t == CV_HOST || !v.t) return v; break; default: break;
    }
    fail(p, line, "can't turn this value (kind %d) into %s", v.t, t->name);
}

// ---- running
typedef enum { R_NEXT, R_BREAK, R_CONTINUE, R_RETURN } flow;
static cs_val eval(cs_program *p, frame *f, cs_node *n); static flow exec(cs_program *p, frame *f, cs_node *n);
static cs_val invoke(cs_program *p, cs_method *m, cs_heap *self, frame *from, cs_node *a, int line);
static cs_val *local_at(frame *f, int i) { return f->ref && f->ref[i] ? f->ref[i] : &f->v[i]; }
static cs_val enum_value(cs_program *p, cs_class *c, const char *n) { int64_t v = 0; for (cs_enumval *e = c->vals; e; e = e->next, v++) { if (!e->ready) { if (e->init) v = eval(p, NULL, e->init).i; e->v = v; e->ready = 1; } v = e->v; if (e->name == n) { cs_val r = c->under_u32 ? cs_uint((uint32_t)v) : cs_int((int32_t)v); r.cst = 1; return r; } } return (cs_val){ 0 }; }
static cs_val *static_at(cs_program *p, cs_field *f, cs_class *c) { if (!f->ready) { const char *was = p->file; p->file = c->file; f->ready = 1; f->sval = f->init ? coerce(p, eval(p, NULL, f->init), f->type, f->init->line) : cs_default(p, f->type); f->sval.cst = f->is_const; p->file = was; } return &f->sval; }
static cs_val *place(cs_program *p, frame *f, cs_node *n, cs_type **t) {                // where a variable lives, or NULL for a property of the host
    switch (n->k) {
    case N_LOCAL: *t = n->type; return local_at(f, n->slot);
    case N_FIELD: *t = n->field->type; if (n->field->is_static) return static_at(p, n->field, n->cls); if (!f || !f->self) fail(p, n->line, "%s needs an object", n->name); return &f->self->v[n->field->slot];
    case N_MEMBER: { cs_val o = eval(p, f, n->a); if (o.t == CV_HOST) return NULL; if (!o.t) fail(p, n->line, "NullReferenceException at .%s", n->name); if (o.t != CV_OBJ) fail(p, n->line, "no field %s here", n->name); cs_field *d = field_named(o.h->cls, n->name); if (!d || d->slot < 0) fail(p, n->line, "%s has no field %s", o.h->cls->name, n->name); *t = d->type; return &o.h->v[d->slot]; }
    case N_INDEX: { cs_val o = eval(p, f, n->a), i = eval(p, f, n->b); if (!o.t) fail(p, n->line, "NullReferenceException"); if ((o.t != CV_ARR && o.t != CV_LIST) || !isnum(i)) fail(p, n->line, "this has no elements"); if (i.i < 0 || i.i >= o.h->n) fail(p, n->line, "IndexOutOfRangeException: %lld of %d", (long long)i.i, o.h->n); *t = o.h->elem; return &o.h->v[i.i]; }
    default: fail(p, n->line, "this can't be changed");
    }
}
static int same(cs_val a, cs_val b) {
    if (isnum(a) && isnum(b)) return (a.t == CV_F64 ? a.d : (double)a.i) == (b.t == CV_F64 ? b.d : (double)b.i); if (a.t != b.t) return 0; if (a.t == CV_NULL) return 1; if (a.t == CV_BOOL) return a.i == b.i; if (a.t == CV_STR) return !strcmp(a.h->s, b.h->s); return a.h == b.h;
}
static void text(cs_val v, char *b, size_t n) { if (v.t == CV_STR) snprintf(b, n, "%s", v.h->s); else if (v.t == CV_F64) snprintf(b, n, "%.15g", v.d); else if (v.t == CV_BOOL) snprintf(b, n, "%s", v.i ? "True" : "False"); else if (v.t == CV_NULL) *b = 0; else if (v.t == CV_OBJ) snprintf(b, n, "%s", v.h->cls->name); else snprintf(b, n, "%lld", (long long)v.i); }
static cs_val arith(cs_program *p, int op, cs_val a, cs_val b, int line) {
    if (op == O_EQ || op == O_NE) return cs_bool(same(a, b) == (op == O_EQ));
    if (op == '+' && (a.t == CV_STR || b.t == CV_STR)) { char x[2000], y[2000]; text(a, x, sizeof x); text(b, y, sizeof y); char z[4000]; snprintf(z, sizeof z, "%s%s", x, y); return cs_string(p, z); }
    if (a.t == CV_BOOL && b.t == CV_BOOL && (op == '&' || op == '|' || op == '^')) return cs_bool(op == '&' ? a.i & b.i : op == '|' ? a.i | b.i : a.i ^ b.i);
    if (!isnum(a) || !isnum(b)) fail(p, line, a.t && b.t ? "this operation needs numbers" : "NullReferenceException");
    if (a.t == CV_F64 || b.t == CV_F64) { double x = a.t == CV_F64 ? a.d : (double)a.i, y = b.t == CV_F64 ? b.d : (double)b.i; cs_val r = { .t = CV_F64 }; switch (op) { case '+': r.d = x + y; return r; case '-': r.d = x - y; return r; case '*': r.d = x * y; return r; case '/': r.d = x / y; return r; case '%': r.d = fmod(x, y); return r; case '<': return cs_bool(x < y); case '>': return cs_bool(x > y); case O_LE: return cs_bool(x <= y); case O_GE: return cs_bool(x >= y); } fail(p, line, "unknown operation"); }
    int t = a.t == CV_I64 || b.t == CV_I64 ? CV_I64 : a.t == b.t ? a.t : (a.t == CV_I32 ? a.cst && a.i >= 0 : b.cst && b.i >= 0) ? CV_U32 : CV_I64;      // int and uint make long, but a constant int fits into uint
    if (op == O_SHL) t = a.t; int64_t x = a.i, y = b.i, r;
    switch (op) { case '+': r = (int64_t)((uint64_t)x + (uint64_t)y); break; case '-': r = (int64_t)((uint64_t)x - (uint64_t)y); break; case '*': r = (int64_t)((uint64_t)x * (uint64_t)y); break; case '/': case '%': if (!y) fail(p, line, "DivideByZeroException"); r = y == -1 ? (op == '/' ? -x : 0) : op == '/' ? x / y : x % y; break;
    case '&': r = x & y; break; case '|': r = x | y; break; case '^': r = x ^ y; break; case O_SHL: r = x << (y & 31); break; case '<': return cs_bool(x < y); case '>': return cs_bool(x > y); case O_LE: return cs_bool(x <= y); case O_GE: return cs_bool(x >= y); default: fail(p, line, "unknown operation"); }
    return (cs_val){ .t = (uint8_t)t, .cst = a.cst && b.cst, .i = t == CV_I32 ? (int32_t)r : t == CV_U32 ? (uint32_t)r : r };
}
static cs_val construct(cs_program *p, cs_class *c, frame *f, cs_node *a, int line) {
    int n = count(a); cs_heap *h = cs_blank(p, c); cs_method *m = c->methods; while (m && !(m->is_ctor && m->np == n)) m = m->next; if (!m && n) fail(p, line, "%s has no constructor with %d arguments", c->name, n);
    frame self = { .self = h, .up = p->top }; const char *was = p->file; p->file = c->file; p->top = &self;                       // the fields first, in the order they are written
    for (cs_field *d = c->fields; d; d = d->next) if (d->slot >= 0 && d->init) h->v[d->slot] = coerce(p, eval(p, &self, d->init), d->type, d->init->line);
    p->top = self.up; p->file = was; if (m) invoke(p, m, h, f, a, line); return of(h);
}
static cs_val builtin(cs_program *p, frame *f, cs_val o, cs_node *n) {                  // methods of List, its enumerator, Random, String and arrays
    const char *m = n->a->name; cs_val a[4] = { 0 }; int k = 0; for (cs_node *x = n->b; x && k < 4; x = x->next) a[k++] = eval(p, f, x); cs_heap *h = o.h;
#define M(s, c) (!strcmp(m, s) && k == (c))
    if (o.t == CV_LIST) {
        if (M("Add", 1)) { cs_list_add(h, coerce(p, a[0], h->elem, n->line)); return (cs_val){ 0 }; } if (M("Clear", 0)) { h->n = 0; h->version++; return (cs_val){ 0 }; } if (M("TrimExcess", 0)) { if (h->n < (int)(h->cap * 0.9)) h->cap = h->n; return (cs_val){ 0 }; }
        if (M("GetEnumerator", 0)) { cs_heap *i = alloc(p, CV_ITER); i->elem = h->elem; i->it.list = h; i->it.at = -1; i->it.version = h->version; return of(i); }
        int i = -1; if (M("Remove", 1) || M("Contains", 1) || M("IndexOf", 1)) { i = 0; while (i < h->n && !same(h->v[i], a[0])) i++; } if (M("Contains", 1)) return cs_bool(i < h->n); if (M("IndexOf", 1)) return cs_int(i < h->n ? i : -1); if (M("RemoveAt", 1)) { i = (int)a[0].i; if (i < 0 || i >= h->n) fail(p, n->line, "ArgumentOutOfRangeException"); }
        if (i >= 0) { if (i == h->n) return cs_bool(0); memmove(h->v + i, h->v + i + 1, (size_t)(--h->n - i) * sizeof *h->v); h->version++; return cs_bool(1); }
    }
    if (o.t == CV_ITER && M("MoveNext", 0)) { if (h->it.version != h->it.list->version) fail(p, n->line, "InvalidOperationException: the list was changed"); if (h->it.at < h->it.list->n) h->it.at++; return cs_bool(h->it.at < h->it.list->n); }
    if (o.t == CV_ITER && M("Dispose", 0)) return (cs_val){ 0 };
    if (o.t == CV_RANDOM) { if (M("NextDouble", 0)) return (cs_val){ .t = CV_F64, .d = sample(h) }; if (M("Next", 0)) return cs_int((int32_t)(sample(h) * INT32_MAX)); if (M("Next", 1)) return cs_int((int32_t)(sample(h) * (double)a[0].i)); if (M("Next", 2)) { if (a[0].i > a[1].i) fail(p, n->line, "ArgumentOutOfRangeException"); return cs_int((int32_t)((int64_t)(sample(h) * (double)(a[1].i - a[0].i)) + a[0].i)); } }
    if (o.t == CV_STR) { if (M("Equals", 1)) return cs_bool(same(o, a[0])); if (M("ToString", 0)) return o; if (M("ToLower", 0) || M("ToUpper", 0)) { cs_val r = cs_string(p, h->s); for (char *c = r.h->s; *c; c++) *c = (char)(m[2] == 'L' ? tolower(*c) : toupper(*c)); return r; } if (M("StartsWith", 1)) return cs_bool(!strncmp(h->s, a[0].h->s, strlen(a[0].h->s))); }
    if (M("ToString", 0)) { char b[200]; text(o, b, sizeof b); return cs_string(p, b); }
    fail(p, n->line, "the function %s is not supported here", m);
}
static cs_val call(cs_program *p, frame *f, cs_node *n) {
    if (!n->a) { cs_method *m = method_named(n->cls, n->name, count(n->b)); return invoke(p, m, m->is_static ? NULL : f->self, f, n->b, n->line); }
    cs_node *t = n->a->a; const char *name = n->a->name;
    if (t->k == N_TYPE) { if (t->cls) return invoke(p, method_named(t->cls, name, count(n->b)), NULL, f, n->b, n->line); cs_val s = eval(p, f, n->b); if (s.t != CV_STR) fail(p, n->line, "NullReferenceException"); return cs_int(cs_id(s.h->s)); }      // IDMaker.FromString
    cs_val o = eval(p, f, t); if (!o.t) fail(p, n->line, "NullReferenceException at .%s()", name);
    if (o.t == CV_OBJ) { cs_method *m = method_named(o.h->cls, name, count(n->b)); if (!m) fail(p, n->line, "%s has no %s with %d arguments", o.h->cls->name, name, count(n->b)); return invoke(p, m, o.h, f, n->b, n->line); }
    if (o.t != CV_HOST) return builtin(p, f, o, n);
    cs_val a[16] = { 0 }, r = { 0 }, *back[16] = { 0 }; cs_type *ty[16]; int k = 0;
    for (cs_node *x = n->b; x; x = x->next, k++) { if (k == 16) fail(p, n->line, "too many arguments"); if (x->k == N_REF) { back[k] = place(p, f, x->a, &ty[k]); if (!back[k]) fail(p, n->line, "ref needs a variable"); a[k] = *back[k]; } else a[k] = eval(p, f, x); }
    const char *e = p->host.call(p->host.ctx, name, a, k, &r); if (e) fail(p, n->line, "%s: %s", name, e); for (int i = 0; i < k; i++) if (back[i]) *back[i] = coerce(p, a[i], ty[i], n->line); return r;
}
static cs_val member_of(cs_program *p, cs_val o, cs_node *n) {
    const char *m = n->name; cs_val r = { 0 }; if (!o.t) fail(p, n->line, "NullReferenceException at .%s", m);
    if (o.t == CV_HOST) { const char *e = p->host.get(p->host.ctx, m, &r); if (e) fail(p, n->line, "%s: %s", m, e); return r; }
    if (o.t == CV_OBJ) { cs_field *d = field_named(o.h->cls, m); if (!d) fail(p, n->line, "%s has no field %s", o.h->cls->name, m); return d->slot < 0 ? *static_at(p, d, o.h->cls) : o.h->v[d->slot]; }
    if ((o.t == CV_LIST && !strcmp(m, "Count")) || ((o.t == CV_ARR || o.t == CV_STR) && !strcmp(m, "Length"))) return cs_int(o.h->n);
    if (o.t == CV_ITER && !strcmp(m, "Current")) { cs_heap *l = o.h->it.list; return o.h->it.at >= 0 && o.h->it.at < l->n ? l->v[o.h->it.at] : cs_default(p, l->elem); }
    fail(p, n->line, "no %s here", m);
}
static cs_val eval(cs_program *p, frame *f, cs_node *n) {
    switch (n->k) {
    case N_LIT: if (n->v.t == CV_STR) return cs_string(p, n->name); return n->v;
    case N_THIS: return of(f->self);
    case N_LOCAL: return *local_at(f, n->slot);
    case N_FIELD: { cs_type *t; return *place(p, f, n, &t); }
    case N_MEMBER: if (n->slot == -2) return enum_value(p, n->cls, n->name); return member_of(p, eval(p, f, n->a), n);
    case N_INDEX: { cs_type *t; return *place(p, f, n, &t); }
    case N_CALL: return call(p, f, n);
    case N_NEW: if (n->type->k == TY_LIST) return of(cs_list(p, n->type->elem)); if (n->type->k == TY_RANDOM) { if (!n->a) return of(cs_random(p, (int32_t)(clock_gettime_nsec_np(CLOCK_MONOTONIC) / 1000000))); return of(cs_random(p, (int32_t)coerce(p, eval(p, f, n->a), &PRIM[2], n->line).i)); } if (n->type->k != TY_CLASS) fail(p, n->line, "can't make a new %s", n->type->name); return construct(p, n->type->cls, f, n->a, n->line);
    case N_NEWARR: { cs_val z = eval(p, f, n->a); if (!isnum(z) || z.i < 0 || z.i > 1000000) fail(p, n->line, "OverflowException: array size"); return of(cs_array(p, n->type, (int)z.i)); }
    case N_INITARR: { cs_heap *h = cs_array(p, n->type, count(n->a)); int i = 0; for (cs_node *x = n->a; x; x = x->next) h->v[i++] = coerce(p, eval(p, f, x), n->type, x->line); return of(h); }
    case N_CAST: { cs_val v = eval(p, f, n->a); int c = v.cst; v = coerce(p, v, n->type, n->line); v.cst = (uint8_t)c; return v; }
    case N_UN: { cs_val v = eval(p, f, n->a); if (n->op == '!') { if (v.t != CV_BOOL) fail(p, n->line, "! needs a bool"); return cs_bool(!v.i); } if (!isnum(v)) fail(p, n->line, "this needs a number"); if (n->op == '+') return v; if (n->op == '~') { v.i = v.t == CV_U32 ? (uint32_t)~v.i : ~v.i; return v; } if (v.t == CV_F64) v.d = -v.d; else { if (v.t == CV_U32) v.t = CV_I64; v.i = v.t == CV_I32 ? (int32_t)-v.i : -v.i; } return v; }
    case N_BIN: { cs_val a = eval(p, f, n->a); if (n->op == O_AND || n->op == O_OR) { if (a.t != CV_BOOL) fail(p, n->line, "this needs a bool"); if (a.i == (n->op == O_OR)) return a; a = eval(p, f, n->b); if (a.t != CV_BOOL) fail(p, n->line, "this needs a bool"); return a; } return arith(p, n->op, a, eval(p, f, n->b), n->line); }
    case N_ASSIGN: {
        cs_type *t; cs_val *w = place(p, f, n->a, &t); if (w) { cs_val v = eval(p, f, n->b); w = place(p, f, n->a, &t); v = coerce(p, n->op ? arith(p, n->op, *w, v, n->line) : v, t, n->line); return *w = v; }
        cs_val v = eval(p, f, n->b); if (n->op) v = arith(p, n->op, member_of(p, eval(p, f, n->a->a), n->a), v, n->line); const char *e = p->host.set(p->host.ctx, n->a->name, v); if (e) fail(p, n->line, "%s: %s", n->a->name, e); return v;
    }
    case N_INCDEC: { cs_type *t; cs_val *w = place(p, f, n->a, &t), was; if (!w) fail(p, n->line, "this can't be changed"); was = *w; *w = coerce(p, arith(p, '+', was, (cs_val){ .t = CV_I32, .i = n->op }, n->line), t, n->line); return n->slot ? was : *w; }
    case N_TYPE: fail(p, n->line, "%s is not a value", n->name ? n->name : n->cls->name);
    default: fail(p, n->line, "not an expression");
    }
}
static int truth(cs_program *p, frame *f, cs_node *n) { cs_val v = eval(p, f, n); if (v.t != CV_BOOL) fail(p, n->line, "a condition must be a bool"); return (int)v.i; }
static flow list(cs_program *p, frame *f, cs_node *n) { for (; n; n = n->next) { flow r = exec(p, f, n); if (r) return r; } return R_NEXT; }
static flow exec(cs_program *p, frame *f, cs_node *n) {
    flow r;
    switch (n->k) {
    case N_EMPTY: return R_NEXT;
    case N_BLOCK: return list(p, f, n->a);
    case N_EXPR: eval(p, f, n->a); return R_NEXT;
    case N_DECL: f->v[n->slot] = n->a ? coerce(p, eval(p, f, n->a), n->type, n->line) : cs_default(p, n->type); if (n->op) f->v[n->slot].cst = 1; return R_NEXT;
    case N_IF: return truth(p, f, n->a) ? exec(p, f, n->b) : n->c ? exec(p, f, n->c) : R_NEXT;
    case N_WHILE: while (truth(p, f, n->a)) { r = exec(p, f, n->b); if (r == R_BREAK) break; if (r == R_RETURN) return r; } return R_NEXT;
    case N_FOR: if (n->a) list(p, f, n->a); while (!n->b || truth(p, f, n->b)) { r = exec(p, f, n->d); if (r == R_BREAK) break; if (r == R_RETURN) return r; if (n->c) exec(p, f, n->c); } return R_NEXT;
    case N_FOREACH: {
        cs_val o = eval(p, f, n->a); if (!o.t) fail(p, n->line, "NullReferenceException"); if (o.t != CV_ARR && o.t != CV_LIST) fail(p, n->line, "foreach needs an array or a list"); int ver = o.h->version;
        for (int i = 0; ; i++) { if (o.h->version != ver) fail(p, n->line, "InvalidOperationException: the list was changed"); if (i >= o.h->n) break; f->v[n->slot] = coerce(p, o.h->v[i], n->type, n->line); r = exec(p, f, n->b); if (r == R_BREAK) break; if (r == R_RETURN) return r; } return R_NEXT;
    }
    case N_SWITCH: {
        cs_val v = eval(p, f, n->a); cs_node *hit = NULL, *def = NULL; for (cs_node *s = n->b; s && !hit; s = s->next) { if (s->op) def = s; for (cs_node *l = s->a; l; l = l->next) if (same(v, eval(p, f, l))) { hit = s; break; } } if (!hit) hit = def; if (!hit) return R_NEXT; r = list(p, f, hit->b); return r == R_BREAK ? R_NEXT : r;
    }
    case N_BREAK: return R_BREAK; case N_CONTINUE: return R_CONTINUE;
    case N_RETURN: f->ret = n->a ? eval(p, f, n->a) : (cs_val){ 0 }; return R_RETURN;
    case N_THROW: fail(p, n->line, "an exception of the script");
    case N_TRY: {
        jmp_buf here, *up = p->trap; frame *top = p->top; int depth = p->depth; const char *file = p->file; p->trap = &here; volatile flow got = R_NEXT;
        if (!setjmp(here)) got = exec(p, f, n->a); else { p->top = top; p->depth = depth; p->file = file; p->trap = up; if (n->b) got = exec(p, f, n->b); else { if (n->c) exec(p, f, n->c); longjmp(*up, 1); } } p->trap = up; if (n->c) exec(p, f, n->c); return got;
    }
    default: fail(p, n->line, "not a statement");
    }
}
static cs_val invoke(cs_program *p, cs_method *m, cs_heap *self, frame *from, cs_node *a, int line) {
    if (++p->depth > 200) fail(p, line, "StackOverflowException"); cs_val v[m->nslots + 1], *ref[m->nslots + 1]; memset(v, 0, sizeof v); memset(ref, 0, sizeof ref); frame f = { .self = self, .v = v, .ref = ref, .m = m }; int i = 0;
    for (param *q = m->params; q; q = q->next, i++) { if (a) { if (q->byref) { cs_type *t; if (a->k != N_REF || !(ref[i] = place(p, from, a->a, &t))) fail(p, line, "%s needs ref here", m->name); } else v[i] = coerce(p, eval(p, from, a), q->type, line); a = a->next; } else v[i] = (cs_val){ .t = CV_HOST, .host = p }; }     // only Run(object) is called without arguments
    f.up = p->top; p->top = &f; const char *was = p->file; p->file = m->cls->file; if (m->chain) { cs_method *c = m->cls->methods; int n = count(m->chain->b); while (c && !(c->is_ctor && c->np == n)) c = c->next; if (!c) fail(p, line, "no such constructor"); invoke(p, c, self, &f, m->chain->b, line); }
    exec(p, &f, m->body); if (m->ret->k != TY_VOID) f.ret = coerce(p, f.ret, m->ret, line); p->top = f.up; p->file = was; p->depth--; return f.ret;
}

// ---- for the outside
static int guarded(cs_program *p, char *err, size_t cap, void (*go)(cs_program *, void *), void *arg) {
    jmp_buf here, *up = p->trap; frame *top = p->top; int depth = p->depth; const char *file = p->file;                           // the game can start a script while one is running
    p->trap = &here; int bad = setjmp(here); if (bad) snprintf(err, cap, "%s", p->err); else go(p, arg); p->trap = up; p->top = top; p->depth = depth; p->file = file; return bad ? -1 : 0;
}
static void do_link(cs_program *p, void *a) { (void)a; resolve_types(p); link_all(p); }
static void do_parse(cs_program *p, void *src) { lex(p, src); unit(p, ""); if (pk(p)->k != T_EOF) fail(p, pk(p)->line, "unexpected '%s'", show(pk(p))); }
cs_program *cs_load(const char **files, int n, const cs_host *host, char *err, size_t cap) {
    cs_program *p = calloc(1, sizeof *p); p->host = *host;
    for (int i = 0; i < n; i++) {
        FILE *f = fopen(files[i], "rb"); if (!f) { snprintf(err, cap, "%s: can't be opened", files[i]); cs_free(p); return NULL; } fseek(f, 0, SEEK_END); long z = ftell(f); rewind(f); char *b = calloc(1, (size_t)z + 1); fread(b, 1, (size_t)z, f); fclose(f);
        const char *s = strrchr(files[i], '/'); p->file = NAME(s ? s + 1 : files[i]); int r = guarded(p, err, cap, do_parse, b); free(b); free(p->tok); p->tok = NULL; if (r) { cs_free(p); return NULL; }
    }
    if (guarded(p, err, cap, do_link, NULL)) { cs_free(p); return NULL; } return p;
}
cs_class *cs_script_class(cs_program *p, const char *name) { cs_class *r = NULL; for (cs_class *c = p->classes; c; c = c->next) if (c->script && (!name || !strcmp(c->name, name))) r = c; return r; }
struct job { cs_class *c; cs_heap *h; };
static void do_create(cs_program *p, void *a) { struct job *j = a; p->file = j->c->file; j->h = construct(p, j->c, NULL, NULL, 0).h; }
static void do_run(cs_program *p, void *a) { struct job *j = a; cs_method *m = method_named(j->h->cls, NAME("Run"), 1); if (!m) fail(p, 0, "%s has no Run", j->h->cls->name); invoke(p, m, j->h, NULL, NULL, 0); }
cs_heap *cs_create(cs_program *p, cs_class *c, char *err, size_t cap) { struct job j = { c, NULL }; return guarded(p, err, cap, do_create, &j) ? NULL : j.h; }
int cs_run(cs_program *p, cs_heap *obj, char *err, size_t cap) { struct job j = { NULL, obj }; return guarded(p, err, cap, do_run, &j); }
void cs_keep(cs_program *p, cs_heap *obj, int on) { for (int i = 0; i < p->nkept; i++) if (p->kept[i] == obj) { if (!on) p->kept[i] = p->kept[--p->nkept]; return; } if (on && p->nkept < 64) p->kept[p->nkept++] = obj; }
static void mark(cs_val v) { if (v.t < CV_STR || v.t == CV_HOST || !v.h || v.h->mark) return; v.h->mark = 1; if (v.h->t == CV_OBJ || v.h->t == CV_ARR || v.h->t == CV_LIST) for (int i = 0; i < v.h->n; i++) mark(v.h->v[i]); if (v.h->t == CV_ITER) mark(of(v.h->it.list)); }
static void release(cs_heap *h) { if (h->t == CV_STR) free(h->s); else if (h->t == CV_OBJ || h->t == CV_ARR || h->t == CV_LIST) free(h->v); free(h); }
void cs_collect(cs_program *p) {                          // between runs only: no local variables are alive then
    if (p->trap) return;
    for (int i = 0; i < p->nkept; i++) mark(of(p->kept[i])); for (cs_class *c = p->classes; c; c = c->next) for (cs_field *f = c->fields; f; f = f->next) if (f->is_static && f->ready) mark(f->sval);
    for (cs_heap **q = &p->heap; *q; ) { cs_heap *h = *q; if (h->mark) h->mark = 0, q = &h->next; else *q = h->next, release(h); }
}
void cs_free(cs_program *p) { for (cs_heap *h = p->heap, *n; h; h = n) n = h->next, release(h); for (chunk *c = p->mem, *n; c; c = n) n = c->next, free(c); free(p->names.s); free(p->tok); free(p); }
void cs_full_name(const cs_class *c, char *out, size_t cap) { if (c->outer) { cs_full_name(c->outer, out, cap); strlcat(out, "+", cap); } else snprintf(out, cap, "%s%s", c->ns, *c->ns ? "." : ""); strlcat(out, c->name, cap); }
cs_class *cs_find_class(cs_program *p, const char *full) { char b[300]; for (cs_class *c = p->classes; c; c = c->next) { cs_full_name(c, b, sizeof b); if (!strcmp(b, full)) return c; } return NULL; }
