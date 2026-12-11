// A small interpreter for the game's C# scenario scripts (Data/Scenarios/*.cs).
// It covers the part of the language they use; anything else is an error that names the file and line.
#pragma once
#include <stddef.h>
#include <stdint.h>

typedef enum { CV_NULL, CV_BOOL, CV_I32, CV_U32, CV_I64, CV_F64, CV_STR, CV_OBJ, CV_ARR, CV_LIST, CV_ITER, CV_RANDOM, CV_HOST } cv_kind;
typedef struct cs_heap cs_heap;
typedef struct { uint8_t t, cst; union { int64_t i; double d; cs_heap *h; void *host; }; } cs_val;       // cst: the value of a constant expression

typedef enum { TY_VOID, TY_BOOL, TY_I32, TY_U32, TY_I64, TY_F64, TY_STR, TY_OBJECT, TY_CLASS, TY_ENUM, TY_ARRAY, TY_LIST, TY_ITER, TY_RANDOM, TY_HOST, TY_HOSTENUM } ty_kind;
typedef struct cs_class cs_class; typedef struct cs_node cs_node; typedef struct cs_method cs_method;
typedef struct cs_type { ty_kind k; const char *name; struct cs_type *elem; cs_class *cls; } cs_type;

typedef struct cs_field { const char *name; cs_type *type; cs_node *init; uint8_t is_static, is_const, nonser, ready; int slot; cs_val sval; struct cs_field *next; } cs_field;
typedef struct cs_enumval { const char *name; int64_t v; cs_node *init; uint8_t ready; struct cs_enumval *next; } cs_enumval;
struct cs_class { const char *name, *ns; char kind; cs_class *outer, *next; cs_field *fields; cs_method *methods; cs_enumval *vals; int nslots; uint8_t script, under_u32, serializable; const char *file; };   // kind: c class, s struct, e enum

struct cs_heap { cs_heap *next; uint8_t mark, t; cs_class *cls; cs_type *elem; int n, cap, version; union { char *s; cs_val *v; struct { int32_t inext, inextp, seed[56]; } r; struct { cs_heap *list; int at, version; } it; }; };

typedef struct cs_program cs_program;
typedef struct cs_host {                                  // what the scripts see of the game; each returns NULL or the text of an exception
    void *ctx;
    const char *(*call)(void *ctx, const char *name, cs_val *args, int n, cs_val *ret);      // ref and out arguments are written back from args
    const char *(*get)(void *ctx, const char *name, cs_val *out);
    const char *(*set)(void *ctx, const char *name, cs_val v);
    int (*enumval)(const char *type, const char *name, int32_t *out);                          // 1 if it exists
    int (*has)(const char *name);                                                              // 1 for a known method or property
} cs_host;

cs_program *cs_load(const char **files, int n, const cs_host *host, char *err, size_t cap);    // NULL and err on failure
cs_class *cs_script_class(cs_program *p, const char *name);                                    // the IScript called `name`, or the last one if NULL
cs_heap *cs_create(cs_program *p, cs_class *c, char *err, size_t cap);                         // new c()
int cs_run(cs_program *p, cs_heap *obj, char *err, size_t cap);                                // obj.Run(game): 0, or -1 with the exception
void cs_keep(cs_program *p, cs_heap *obj, int on);                                             // keep obj alive between runs
void cs_collect(cs_program *p); void cs_free(cs_program *p);

// for the host and for saving
cs_val cs_int(int32_t v), cs_uint(uint32_t v), cs_bool(int v), cs_string(cs_program *p, const char *utf8);
cs_heap *cs_array(cs_program *p, cs_type *elem, int n), *cs_blank(cs_program *p, cs_class *c), *cs_list(cs_program *p, cs_type *elem), *cs_random(cs_program *p, int32_t seed);
void cs_list_add(cs_heap *l, cs_val v);
cs_class *cs_find_class(cs_program *p, const char *full);                                      // "Scripts.Outer+Inner"
void cs_full_name(const cs_class *c, char *out, size_t cap);
cs_type *cs_prim(ty_kind k); cs_val cs_default(cs_program *p, cs_type *t);
int32_t cs_id(const char *name);                                                               // IDMaker.FromString: FNV-1 of the lowercase name
