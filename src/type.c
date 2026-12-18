#include "type.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

/* singleton primitives */
static Type *g_prims[T_UNKNOWN + 1];
static int g_next_var_id = 1;

/* every T_VAR ever created, paired with the fallback type it should
 * collapse to if inference never pins it down to anything concrete
 * (e.g. a bare `let y = 1.5` defaults to `float`, `let x = 10` to `int`). */
typedef struct { Type *var; Type *fallback; } PendingVar;
static PendingVar *g_all_vars = NULL;
static size_t g_all_vars_len = 0, g_all_vars_cap = 0;

static Type *type_alloc(TypeTag tag) {
    Type *t = xmalloc(sizeof(Type));
    t->tag = tag;
    t->elem = NULL;
    t->key = NULL;
    t->name = NULL;
    t->struct_info = NULL;
    t->enum_info = NULL;
    t->var_id = 0;
    t->var_bound = NULL;
    return t;
}

void type_system_init(void) {
    for (TypeTag tg = T_INT; tg <= T_UNKNOWN; tg++) g_prims[tg] = type_alloc(tg);
    g_next_var_id = 1;
    g_all_vars_len = 0;
}

Type *type_prim(TypeTag tag) { return g_prims[tag]; }

Type *type_pointer(Type *inner) {
    Type *t = type_alloc(T_POINTER);
    t->elem = inner;
    return t;
}
Type *type_array(Type *elem) {
    Type *t = type_alloc(T_ARRAY);
    t->elem = elem;
    return t;
}
Type *type_map(Type *key, Type *val) {
    Type *t = type_alloc(T_MAP);
    t->key = key;
    t->elem = val;
    return t;
}
Type *type_struct_named(const char *name) {
    Type *t = type_alloc(T_STRUCT);
    t->name = xstrdup(name);
    return t;
}
bool (*type_conforms_hook)(const char *, const char *) = NULL;
Type *type_chan(Type *elem) {
    Type *t = type_alloc(T_CHAN);
    t->elem = elem;
    return t;
}
Type *type_nullable(Type *elem) {
    Type *t = type_alloc(T_NULLABLE);
    t->elem = elem;
    return t;
}
Type *type_interface_named(const char *name) {
    Type *t = type_alloc(T_INTERFACE);
    t->name = xstrdup(name);
    return t;
}
Type *type_enum_named(const char *name) {
    Type *t = type_alloc(T_ENUM);
    t->name = xstrdup(name);
    return t;
}
Type *type_fresh_var_default(Type *fallback) {
    Type *t = type_alloc(T_VAR);
    t->var_id = g_next_var_id++;
    if (g_all_vars_len >= g_all_vars_cap) {
        g_all_vars_cap = g_all_vars_cap ? g_all_vars_cap * 2 : 32;
        g_all_vars = xrealloc(g_all_vars, sizeof(PendingVar) * g_all_vars_cap);
    }
    g_all_vars[g_all_vars_len++] = (PendingVar){ .var = t, .fallback = fallback };
    return t;
}

Type *type_fresh_var(void) { return type_fresh_var_default(type_prim(T_INT)); }

void type_default_all_unbound(void) {
    for (size_t i = 0; i < g_all_vars_len; i++) {
        Type *v = g_all_vars[i].var;
        if (v->var_bound == NULL) v->var_bound = g_all_vars[i].fallback;
    }
}

Type *type_resolve(Type *t) {
    while (t && t->tag == T_VAR && t->var_bound) t = t->var_bound;
    return t;
}

Type *type_force_default(Type *t) {
    Type *r = type_resolve(t);
    if (r->tag != T_VAR) return r;
    for (size_t i = 0; i < g_all_vars_len; i++) {
        if (g_all_vars[i].var == r) {
            r->var_bound = g_all_vars[i].fallback;
            return type_resolve(r);
        }
    }
    /* not a registered var (shouldn't happen) - fall back to int */
    r->var_bound = type_prim(T_INT);
    return type_prim(T_INT);
}

bool type_unify(Type *a, Type *b) {
    a = type_resolve(a);
    b = type_resolve(b);
    if (a == b) return true;
    if (a->tag == T_UNKNOWN || b->tag == T_UNKNOWN) return true;
    if (a->tag == T_VAR) { a->var_bound = b; return true; }
    if (b->tag == T_VAR) { b->var_bound = a; return true; }
    /* null safety: unify(expected, actual). ?T accepts T, ?T and null; a plain T
     * never accepts a nullable value or null. */
    if (a->tag == T_NULLABLE) {
        if (b->tag == T_NULL) return true;
        if (b->tag == T_NULLABLE) return type_unify(a->elem, b->elem);
        return type_unify(a->elem, b);
    }
    if (b->tag == T_NULLABLE) return false;
    if (a->tag == T_NULL || b->tag == T_NULL) return false;
    /* a struct value converts to an interface it declares conformance to */
    if (a->tag == T_INTERFACE && b->tag == T_STRUCT)
        return type_conforms_hook && type_conforms_hook(b->name, a->name);
    if (a->tag == T_STRUCT && b->tag == T_INTERFACE)
        return type_conforms_hook && type_conforms_hook(a->name, b->name);
    if (a->tag != b->tag) return false;
    switch (a->tag) {
        case T_POINTER: return type_unify(a->elem, b->elem);
        case T_ARRAY: case T_CHAN: return type_unify(a->elem, b->elem);
        case T_MAP: return type_unify(a->key, b->key) && type_unify(a->elem, b->elem);
        case T_STRUCT: case T_INTERFACE: return strcmp(a->name, b->name) == 0;
        case T_ENUM: return strcmp(a->name, b->name) == 0;
        default: return true; /* matching primitive tags */
    }
}

bool type_equal(Type *a, Type *b) {
    a = type_resolve(a); b = type_resolve(b);
    if (a == b) return true;
    if (a->tag != b->tag) return false;
    switch (a->tag) {
        case T_POINTER: return type_equal(a->elem, b->elem);
        case T_NULLABLE: case T_CHAN: return type_equal(a->elem, b->elem);
        case T_ARRAY: return type_equal(a->elem, b->elem);
        case T_MAP: return type_equal(a->key, b->key) && type_equal(a->elem, b->elem);
        case T_STRUCT: case T_INTERFACE: return strcmp(a->name, b->name) == 0;
        case T_ENUM: return strcmp(a->name, b->name) == 0;
        default: return true;
    }
}

bool type_is_numeric(Type *t) {
    t = type_resolve(t);
    return type_is_integer(t) || type_is_float(t);
}
bool type_is_integer(Type *t) {
    t = type_resolve(t);
    switch (t->tag) {
        case T_INT: case T_UINT:
        case T_INT8: case T_INT16: case T_INT32: case T_INT64:
        case T_UINT8: case T_UINT16: case T_UINT32: case T_UINT64:
        case T_CHAR:
            return true;
        default: return false;
    }
}
bool type_is_float(Type *t) {
    t = type_resolve(t);
    return t->tag == T_FLOAT || t->tag == T_FLOAT32 || t->tag == T_FLOAT64;
}
bool type_is_pointerish(Type *t) {
    t = type_resolve(t);
    return t->tag == T_POINTER || t->tag == T_STRUCT || t->tag == T_INTERFACE || t->tag == T_NULLABLE || t->tag == T_ARRAY || t->tag == T_MAP;
}

static const char *PRIM_NAMES[] = {
    [T_INT]="int", [T_UINT]="uint", [T_FLOAT]="float", [T_BOOL]="bool",
    [T_CHAR]="char", [T_STRING]="string",
    [T_INT8]="int8", [T_INT16]="int16", [T_INT32]="int32", [T_INT64]="int64",
    [T_UINT8]="uint8", [T_UINT16]="uint16", [T_UINT32]="uint32", [T_UINT64]="uint64",
    [T_FLOAT32]="float32", [T_FLOAT64]="float64",
    [T_VOID]="void", [T_ERROR_T]="error", [T_NULL]="null", [T_SELF]="Self",
};

Type *type_lookup_primitive_name(const char *name) {
    for (TypeTag tg = T_INT; tg <= T_FLOAT64; tg++) {
        if (PRIM_NAMES[tg] && strcmp(PRIM_NAMES[tg], name) == 0) return type_prim(tg);
    }
    if (strcmp(name, "void") == 0) return type_prim(T_VOID);
    if (strcmp(name, "error") == 0) return type_prim(T_ERROR_T);
    return NULL;
}

const char *type_display(Type *t) {
    /* rotating buffers: callers often format two types in one diagnostic */
    static char pool[8][512];
    static unsigned next = 0;
    char *buf = pool[next++ & 7];
    t = type_resolve(t);
    switch (t->tag) {
        case T_POINTER: {
            char inner[400]; snprintf(inner, sizeof(inner), "%s", type_display(t->elem));
            snprintf(buf, 512, "*%s", inner);
            return buf;
        }
        case T_ARRAY: {
            char inner[400]; snprintf(inner, sizeof(inner), "%s", type_display(t->elem));
            snprintf(buf, 512, "array<%s>", inner);
            return buf;
        }
        case T_MAP: {
            char k[200], v[200];
            snprintf(k, sizeof(k), "%s", type_display(t->key));
            snprintf(v, sizeof(v), "%s", type_display(t->elem));
            snprintf(buf, 512, "map<%s,%s>", k, v);
            return buf;
        }
        case T_CHAN: {
            char inner[400]; snprintf(inner, sizeof(inner), "%s", type_display(t->elem));
            snprintf(buf, 512, "chan<%s>", inner);
            return buf;
        }
        case T_NULLABLE: {
            char inner[400]; snprintf(inner, sizeof(inner), "%s", type_display(t->elem));
            snprintf(buf, 512, "?%s", inner);
            return buf;
        }
        case T_STRUCT: case T_INTERFACE: snprintf(buf, 512, "%s", t->name); return buf;
        case T_ENUM: snprintf(buf, 512, "%s", t->name); return buf;
        case T_VAR: snprintf(buf, 512, "<inferred>"); return buf;
        case T_UNKNOWN: snprintf(buf, 512, "<unknown>"); return buf;
        default:
            snprintf(buf, 512, "%s", PRIM_NAMES[t->tag] ? PRIM_NAMES[t->tag] : "?");
            return buf;
    }
}
