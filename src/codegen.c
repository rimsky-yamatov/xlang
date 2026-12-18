#include "codegen.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>

static int g_tmp_counter = 0;
static char *fresh_tmp(const char *base) {
    char buf[64];
    snprintf(buf, sizeof(buf), "_%s%d", base, g_tmp_counter++);
    return xstrdup(buf);
}

/* ==================== name mangling ==================== */

static char *mangle_var(const char *n)   { StrBuf sb; sb_init(&sb); sb_append(&sb, "xv_"); sb_append(&sb, n); return sb_take(&sb); }
static char *mangle_field(const char *n) { StrBuf sb; sb_init(&sb); sb_append(&sb, "f_");  sb_append(&sb, n); return sb_take(&sb); }
static char *mangle_fn(const char *n)    { StrBuf sb; sb_init(&sb); sb_append(&sb, "xfn_"); sb_append(&sb, n); return sb_take(&sb); }
static char *mangle_struct(const char *n){ StrBuf sb; sb_init(&sb); sb_append(&sb, "X_");   sb_append(&sb, n); return sb_take(&sb); }
static char *mangle_global(const char *n){ StrBuf sb; sb_init(&sb); sb_append(&sb, "xg_");  sb_append(&sb, n); return sb_take(&sb); }
static char *mangle_enum(const char *n)  { StrBuf sb; sb_init(&sb); sb_append(&sb, "XE_");  sb_append(&sb, n); return sb_take(&sb); }
static char *mangle_method(const char *st, const char *me) {
    StrBuf sb; sb_init(&sb); sb_append(&sb, "X_"); sb_append(&sb, st); sb_append(&sb, "_m_"); sb_append(&sb, me);
    return sb_take(&sb);
}
static char *mangle_ctor(const char *st) {
    StrBuf sb; sb_init(&sb); sb_append(&sb, "X_"); sb_append(&sb, st); sb_append(&sb, "_new");
    return sb_take(&sb);
}

/* ==================== type -> C type name ==================== */

typedef enum { EK_INT, EK_FLOAT, EK_PTR } ElemKind;

static ElemKind elem_kind(Type *t) {
    t = type_resolve(t);
    if (type_is_float(t)) return EK_FLOAT;
    if (type_is_integer(t) || t->tag == T_ENUM) return EK_INT;
    return EK_PTR;
}

static char *c_type(Type *t) {
    t = type_resolve(t);
    switch (t->tag) {
        case T_INT: case T_INT64: return xstrdup("int64_t");
        case T_UINT: case T_UINT64: return xstrdup("uint64_t");
        case T_INT8: return xstrdup("int8_t");
        case T_INT16: return xstrdup("int16_t");
        case T_INT32: return xstrdup("int32_t");
        case T_UINT8: return xstrdup("uint8_t");
        case T_UINT16: return xstrdup("uint16_t");
        case T_UINT32: return xstrdup("uint32_t");
        case T_FLOAT: case T_FLOAT64: return xstrdup("double");
        case T_FLOAT32: return xstrdup("float");
        case T_BOOL: return xstrdup("bool");
        case T_CHAR: return xstrdup("uint8_t");
        case T_STRING: return xstrdup("x_string");
        case T_VOID: return xstrdup("void");
        case T_ERROR_T: return xstrdup("x_error");
        case T_POINTER: { char *inner = c_type(t->elem); StrBuf sb; sb_init(&sb); sb_append(&sb, inner); sb_append_char(&sb, '*'); free(inner); return sb_take(&sb); }
        case T_ARRAY: return xstrdup("x_array*");
        case T_MAP: return xstrdup("x_map*");
        case T_STRUCT: { char *nm = mangle_struct(t->name); StrBuf sb; sb_init(&sb); sb_append(&sb, nm); sb_append_char(&sb, '*'); free(nm); return sb_take(&sb); }
        case T_INTERFACE: return xstrdup("void*");
        case T_NULLABLE: return c_type(t->elem);
        case T_CHAN: return xstrdup("x_chan*");
        case T_ENUM: return mangle_enum(t->name);
        case T_NULL: return xstrdup("void*");
        case T_SELF: return xstrdup("void*");
        case T_VAR: return xstrdup("int64_t");
        case T_UNKNOWN: return xstrdup("int64_t");
    }
    return xstrdup("int64_t");
}

/* default value used as a defensive trailing `return` so no non-void C
 * function can ever fall off the end (UB) even if X-level control flow
 * already covers every case explicitly. */
static char *default_value_expr(Type *t) {
    t = type_resolve(t);
    switch (t->tag) {
        case T_VOID: return NULL;
        case T_BOOL: return xstrdup("false");
        case T_STRING: return xstrdup("(x_string){0}");
        case T_ERROR_T: return xstrdup("(x_error){0}");
        case T_POINTER: case T_ARRAY: case T_MAP: case T_STRUCT: case T_INTERFACE: case T_NULLABLE: case T_CHAN: case T_NULL: case T_SELF:
            return xstrdup("NULL");
        case T_FLOAT: case T_FLOAT32: case T_FLOAT64:
            return xstrdup("0.0");
        default:
            return xstrdup("0");
    }
}

/* ==================== C string literal escaping ==================== */

static char *c_escape_string(const char *s, size_t len) {
    StrBuf sb; sb_init(&sb);
    sb_append_char(&sb, '"');
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)s[i];
        switch (c) {
            case '\n': sb_append(&sb, "\\n"); break;
            case '\t': sb_append(&sb, "\\t"); break;
            case '\r': sb_append(&sb, "\\r"); break;
            case '\\': sb_append(&sb, "\\\\"); break;
            case '"': sb_append(&sb, "\\\""); break;
            default:
                if (c < 0x20 || c == 0x7f) sb_appendf(&sb, "\\%03o", c);
                else sb_append_char(&sb, (char)c);
        }
    }
    sb_append_char(&sb, '"');
    return sb_take(&sb);
}

static char *gen_string_literal_expr(const char *decoded, size_t len) {
    char *lit = c_escape_string(decoded, len);
    StrBuf sb; sb_init(&sb);
    sb_appendf(&sb, "((x_string){ .data = %s, .len = %zdLL })", lit, len);
    free(lit);
    return sb_take(&sb);
}

/* ==================== expression codegen ==================== */

static char *gen_expr(Node *e);

static char *gen_call_args(Node *call, size_t skip_from_end) {
    StrBuf sb; sb_init(&sb);
    size_t n = call->list.len - skip_from_end;
    for (size_t i = 0; i < n; i++) {
        if (i) sb_append(&sb, ", ");
        char *a = gen_expr(call->list.items[i]);
        sb_append(&sb, a);
        free(a);
    }
    return sb_take(&sb);
}

static char *gen_struct_construct(Node *call) {
    StructInfo *si = (StructInfo *)call->sema_ref;
    char *ctor = mangle_ctor(si->name);
    StrBuf sb; sb_init(&sb);
    sb_append(&sb, ctor);
    sb_append_char(&sb, '(');
    for (size_t i = 0; i < call->list.len; i++) {
        if (i) sb_append(&sb, ", ");
        char *a = gen_expr(call->list.items[i]);
        sb_append(&sb, a);
        free(a);
    }
    sb_append_char(&sb, ')');
    free(ctor);
    return sb_take(&sb);
}

static char *box_ptr_arg(Node *arg) {
    /* wraps `arg` as a void* suitable for the *_p array/map runtime slot,
     * boxing strings (which are small value structs) onto the heap. */
    Type *t = type_resolve(arg->sema_type);
    char *val = gen_expr(arg);
    StrBuf sb; sb_init(&sb);
    if (t->tag == T_STRING) sb_appendf(&sb, "(void*)xstd_box_string(%s)", val);
    else sb_appendf(&sb, "(void*)(%s)", val);
    free(val);
    return sb_take(&sb);
}

static char *unbox_ptr_result(const char *raw_call_expr, Type *elem_t) {
    elem_t = type_resolve(elem_t);
    StrBuf sb; sb_init(&sb);
    if (elem_t->tag == T_STRING) {
        sb_appendf(&sb, "xstd_unbox_string(%s)", raw_call_expr);
    } else {
        char *ct = c_type(elem_t);
        sb_appendf(&sb, "(%s)(%s)", ct, raw_call_expr);
        free(ct);
    }
    return sb_take(&sb);
}

static char *gen_generic_array_call(Node *call, const char *member) {
    PtrVec *args = &call->list;
    StrBuf sb; sb_init(&sb);
    if (strcmp(member, "new") == 0) { sb_append(&sb, "xstd_array_new()"); return sb_take(&sb); }

    Node *arr_node = args->items[0];
    char *arr_c = gen_expr(arr_node);
    Type *arr_t = type_resolve(arr_node->sema_type);
    Type *elem_t = arr_t->elem;
    ElemKind ek = elem_kind(elem_t);
    const char *suf = ek == EK_INT ? "i" : ek == EK_FLOAT ? "f" : "p";

    if (strcmp(member, "push") == 0) {
        char *val = ek == EK_PTR ? box_ptr_arg(args->items[1]) : gen_expr(args->items[1]);
        sb_appendf(&sb, "xstd_array_push_%s(%s, %s)", suf, arr_c, val);
        free(val);
    } else if (strcmp(member, "pop") == 0) {
        char raw[256]; snprintf(raw, sizeof(raw), "xstd_array_pop_%s(%s)", suf, arr_c);
        if (ek == EK_PTR) { char *u = unbox_ptr_result(raw, elem_t); sb_append(&sb, u); free(u); }
        else sb_append(&sb, raw);
    } else if (strcmp(member, "get") == 0) {
        char *idx = gen_expr(args->items[1]);
        char raw[512]; snprintf(raw, sizeof(raw), "xstd_array_get_%s(%s, %s)", suf, arr_c, idx);
        free(idx);
        if (ek == EK_PTR) { char *u = unbox_ptr_result(raw, elem_t); sb_append(&sb, u); free(u); }
        else sb_append(&sb, raw);
    } else if (strcmp(member, "set") == 0) {
        char *idx = gen_expr(args->items[1]);
        char *val = ek == EK_PTR ? box_ptr_arg(args->items[2]) : gen_expr(args->items[2]);
        sb_appendf(&sb, "xstd_array_set_%s(%s, %s, %s)", suf, arr_c, idx, val);
        free(idx); free(val);
    } else if (strcmp(member, "len") == 0) {
        sb_appendf(&sb, "xstd_array_len(%s)", arr_c);
    } else if (strcmp(member, "sort") == 0) {
        sb_appendf(&sb, "xstd_array_sort_%s(%s)", ek == EK_FLOAT ? "f" : "i", arr_c);
    }
    free(arr_c);
    return sb_take(&sb);
}

static bool is_sync_generic(const char *member) {
    return strcmp(member, "chan") == 0 || strcmp(member, "send") == 0 || strcmp(member, "recv") == 0 ||
           strcmp(member, "close") == 0 || strcmp(member, "drained") == 0 || strcmp(member, "wait") == 0;
}

static char *gen_generic_sync_call(Node *call, const char *member) {
    PtrVec *args = &call->list;
    StrBuf sb; sb_init(&sb);
    if (strcmp(member, "chan") == 0) {
        char *cap = gen_expr(args->items[0]);
        sb_appendf(&sb, "xstd_sync_chan(%s)", cap);
        free(cap);
        return sb_take(&sb);
    }
    char *ch = gen_expr(args->items[0]);
    Type *ct = type_resolve(((Node *)args->items[0])->sema_type);
    ElemKind ek = elem_kind(ct->elem);
    const char *suf = ek == EK_INT ? "i" : ek == EK_FLOAT ? "f" : "p";
    if (strcmp(member, "send") == 0) {
        char *val = ek == EK_PTR ? box_ptr_arg(args->items[1]) : gen_expr(args->items[1]);
        sb_appendf(&sb, "xstd_sync_send_%s(%s, %s)", suf, ch, val);
        free(val);
    } else if (strcmp(member, "recv") == 0) {
        char raw[512]; snprintf(raw, sizeof(raw), "xstd_sync_recv_%s(%s)", suf, ch);
        if (ek == EK_PTR) { char *u = unbox_ptr_result(raw, ct->elem); sb_append(&sb, u); free(u); }
        else sb_append(&sb, raw);
    } else if (strcmp(member, "close") == 0) {
        sb_appendf(&sb, "xstd_sync_close(%s)", ch);
    } else if (strcmp(member, "wait") == 0) {
        sb_appendf(&sb, "xstd_sync_wait(%s)", ch);
    } else {
        sb_appendf(&sb, "xstd_sync_drained(%s)", ch);
    }
    free(ch);
    return sb_take(&sb);
}

static char *gen_generic_map_call(Node *call, const char *member) {
    PtrVec *args = &call->list;
    StrBuf sb; sb_init(&sb);
    if (strcmp(member, "new") == 0) { sb_append(&sb, "xstd_map_new()"); return sb_take(&sb); }

    Node *map_node = args->items[0];
    char *map_c = gen_expr(map_node);
    Type *map_t = type_resolve(map_node->sema_type);
    Type *val_t = map_t->elem;
    ElemKind ek = elem_kind(val_t);
    const char *suf = ek == EK_INT ? "i" : ek == EK_FLOAT ? "f" : "p";

    if (strcmp(member, "set") == 0) {
        char *key = gen_expr(args->items[1]);
        char *val = ek == EK_PTR ? box_ptr_arg(args->items[2]) : gen_expr(args->items[2]);
        sb_appendf(&sb, "xstd_map_set_%s(%s, (%s).data, %s)", suf, map_c, key, val);
        free(key); free(val);
    } else if (strcmp(member, "get") == 0) {
        char *key = gen_expr(args->items[1]);
        char raw[512]; snprintf(raw, sizeof(raw), "xstd_map_get_%s(%s, (%s).data)", suf, map_c, key);
        free(key);
        if (ek == EK_PTR) { char *u = unbox_ptr_result(raw, val_t); sb_append(&sb, u); free(u); }
        else sb_append(&sb, raw);
    } else if (strcmp(member, "has") == 0) {
        char *key = gen_expr(args->items[1]);
        sb_appendf(&sb, "xstd_map_has(%s, (%s).data)", map_c, key);
        free(key);
    } else if (strcmp(member, "len") == 0) {
        sb_appendf(&sb, "xstd_map_len(%s)", map_c);
    }
    free(map_c);
    return sb_take(&sb);
}

static char *gen_io_call(Node *call, const char *member) {
    Node *arg = call->list.items[0];
    Type *t = type_resolve(arg->sema_type);
    char *val = gen_expr(arg);
    const char *fn;
    if (t->tag == T_STRING) fn = "str";
    else if (t->tag == T_BOOL) fn = "bool";
    else if (t->tag == T_CHAR) fn = "char";
    else if (type_is_float(t)) fn = "float";
    else fn = "int";
    StrBuf sb; sb_init(&sb);
    sb_appendf(&sb, "xstd_io_%s_%s(%s)", member, fn, val);
    free(val);
    return sb_take(&sb);
}

static char *gen_ns_call(Node *call) {
    Node *callee = call->a;
    Node *base = callee->a;
    Symbol *mod = (Symbol *)base->sema_ref;
    StrBuf sb; sb_init(&sb);

    if (mod->is_c_module) {
        sb_append(&sb, callee->str);
        sb_append_char(&sb, '(');
        for (size_t i = 0; i < call->list.len; i++) {
            if (i) sb_append(&sb, ", ");
            Node *arg = call->list.items[i];
            Type *at = type_resolve(arg->sema_type);
            char *a = gen_expr(arg);
            if (at->tag == T_STRING) sb_appendf(&sb, "(%s).data", a);
            else sb_append(&sb, a);
            free(a);
        }
        sb_append_char(&sb, ')');
        return sb_take(&sb);
    }

    const char *mn = mod->std_module_name;
    if (mn && strcmp(mn, "array") == 0) { char *r = gen_generic_array_call(call, callee->str); sb_append(&sb, r); free(r); return sb_take(&sb); }
    if (mn && strcmp(mn, "sync") == 0 && is_sync_generic(callee->str)) { char *r = gen_generic_sync_call(call, callee->str); sb_append(&sb, r); free(r); return sb_take(&sb); }
    if (mn && strcmp(mn, "map") == 0) { char *r = gen_generic_map_call(call, callee->str); sb_append(&sb, r); free(r); return sb_take(&sb); }
    if (mn && strcmp(mn, "io") == 0 && (strcmp(callee->str, "println") == 0 || strcmp(callee->str, "print") == 0 || strcmp(callee->str, "eprintln") == 0)) {
        char *r = gen_io_call(call, callee->str); sb_append(&sb, r); free(r); return sb_take(&sb);
    }
    if (mn && strcmp(mn, "mem") == 0 && strcmp(callee->str, "free") == 0) {
        char *v = gen_expr(call->list.items[0]);
        sb_appendf(&sb, "xstd_mem_free((void*)(%s))", v);
        free(v);
        return sb_take(&sb);
    }

    /* plain builtin table-driven call, e.g. std.string / std.os / std.fs / ... */
    if (mn) {
        char *args = gen_call_args(call, 0);
        sb_appendf(&sb, "xstd_%s_%s(%s)", mn, callee->str, args);
        free(args);
        return sb_take(&sb);
    }

    /* local-file-module call (e.g. `mathmod::add(...)` from
     * `@import("./math.x")`): the loader merged that file's declarations
     * into the same global scope as regular functions, so this calls
     * exactly like an ordinary function. */
    {
        char *fn = mangle_fn(callee->str);
        char *args = gen_call_args(call, 0);
        sb_appendf(&sb, "%s(%s)", fn, args);
        free(fn); free(args);
    }
    return sb_take(&sb);
}

/* Struct values are heap references in the generated C, so a `.` whose
 * base is a pointer-to-struct dereferences that pointer once first. */
static char *gen_struct_base(Node *base) {
    char *b = gen_expr(base);
    Type *t = base->sema_type ? type_resolve((Type *)base->sema_type) : NULL;
    if (t && t->tag == T_POINTER) {
        StrBuf sb; sb_init(&sb);
        sb_appendf(&sb, "(*%s)", b);
        free(b);
        return sb_take(&sb);
    }
    return b;
}

static char *gen_expr(Node *e) {
    StrBuf sb; sb_init(&sb);
    switch (e->kind) {
        case ND_INT_LIT: {
            Type *rt = type_resolve(e->sema_type);
            if (type_is_float(rt)) sb_appendf(&sb, "%lld.0", e->ival);
            else sb_appendf(&sb, "%lldLL", e->ival);
            break;
        }
        case ND_FLOAT_LIT: {
            char buf[64];
            snprintf(buf, sizeof(buf), "%.17g", e->fval);
            if (!strpbrk(buf, ".eEnN")) { strcat(buf, ".0"); }
            sb_append(&sb, buf);
            break;
        }
        case ND_STRING_LIT: { char *s = gen_string_literal_expr(e->str, strlen(e->str)); sb_append(&sb, s); free(s); break; }
        case ND_CHAR_LIT: sb_appendf(&sb, "((uint8_t)%d)", (int)(unsigned char)e->str[0]); break;
        case ND_BOOL_LIT: sb_append(&sb, e->bval ? "true" : "false"); break;
        case ND_NULL_LIT: sb_append(&sb, "NULL"); break;

        case ND_IDENT: {
            if (e->bval) { char *f = mangle_field(e->str); sb_appendf(&sb, "self->%s", f); free(f); }
            else {
                Symbol *sym = (Symbol *)e->sema_ref;
                if (sym && sym->kind == SYM_VAR) {
                    /* globals vs locals/params: distinguish by scanning is not
                     * available here, so we mangle consistently and rely on
                     * codegen having declared globals with the same prefix
                     * scheme; both use xv_/xg_ - use a flag stashed on Symbol
                     * via owner_struct=="@global" convention set by codegen. */
                    if (sym->owner_struct && strcmp(sym->owner_struct, "@global") == 0) {
                        char *g = mangle_global(sym->name); sb_append(&sb, g); free(g);
                    } else {
                        char *v = mangle_var(sym->name); sb_append(&sb, v); free(v);
                    }
                } else {
                    char *v = mangle_var(e->str); sb_append(&sb, v); free(v);
                }
            }
            break;
        }

        case ND_ARRAY_LIT: {
            char *tmp = fresh_tmp("arr");
            Type *arr_t = type_resolve(e->sema_type);
            ElemKind ek = elem_kind(arr_t->elem);
            const char *suf = ek == EK_INT ? "i" : ek == EK_FLOAT ? "f" : "p";
            sb_appendf(&sb, "({ x_array* %s = xstd_array_new(); ", tmp);
            for (size_t i = 0; i < e->list.len; i++) {
                Node *elt = e->list.items[i];
                char *val = ek == EK_PTR ? box_ptr_arg(elt) : gen_expr(elt);
                sb_appendf(&sb, "xstd_array_push_%s(%s, %s); ", suf, tmp, val);
                free(val);
            }
            sb_appendf(&sb, "%s; })", tmp);
            free(tmp);
            break;
        }

        case ND_BINARY: {
            Type *lt = type_resolve(e->a->sema_type);
            char *l = gen_expr(e->a);
            char *r = gen_expr(e->b);
            if (strcmp(e->str, "??") == 0) {
                char *ct = c_type(lt);
                char *tmp = fresh_tmp("c");
                sb_appendf(&sb, "({ %s %s = %s; %s ? %s : %s; })", ct, tmp, l, tmp, tmp, r);
                free(ct); free(tmp);
            } else if (strcmp(e->str, "+") == 0 && lt->tag == T_STRING) {
                sb_appendf(&sb, "xstd_string_concat(%s, %s)", l, r);
            } else if ((strcmp(e->str, "==") == 0 || strcmp(e->str, "!=") == 0) && lt->tag == T_STRING) {
                sb_appendf(&sb, "(%sxstd_string_eq(%s, %s))", strcmp(e->str, "!=") == 0 ? "!" : "", l, r);
            } else {
                sb_appendf(&sb, "(%s %s %s)", l, e->str, r);
            }
            free(l); free(r);
            break;
        }
        case ND_UNARY: {
            char *a = gen_expr(e->a);
            if (strcmp(e->str, "unwrap") == 0) {
                Type *ut = e->sema_type ? (Type *)e->sema_type : type_prim(T_UNKNOWN);
                char *ct = c_type(ut);
                char *tmp = fresh_tmp("u");
                sb_appendf(&sb, "({ %s %s = %s; if (!%s) xrt_null_panic(\"%s\", %d); %s; })", ct, tmp, a, tmp, e->file ? e->file : "?", e->line, tmp);
                free(ct); free(tmp);
            } else
            if (strcmp(e->str, "&") == 0) sb_appendf(&sb, "(&%s)", a);
            else if (strcmp(e->str, "*") == 0) sb_appendf(&sb, "(*%s)", a);
            else sb_appendf(&sb, "(%s%s)", e->str, a);
            free(a);
            break;
        }

        case ND_SPAWN: {
            /* args are evaluated here, on the spawning thread; the trampoline
             * generated for this node unpacks them on the new thread */
            Node *call = e->a;
            char *tmp = fresh_tmp("sp");
            sb_appendf(&sb, "({ xspawn%d_args *%s = xrt_alloc(sizeof(xspawn%d_args)); ", (int)e->ival, tmp, (int)e->ival);
            for (size_t i = 0; i < call->list.len; i++) {
                char *a = gen_expr(call->list.items[i]);
                sb_appendf(&sb, "%s->a%zu = %s; ", tmp, i, a);
                free(a);
            }
            sb_appendf(&sb, "xrt_thread_spawn(xspawn%d_run, %s); })", (int)e->ival, tmp);
            free(tmp);
            break;
        }
        case ND_CALL: {
            Node *callee = e->a;
            if (e->bval) { char *s = gen_struct_construct(e); sb_append(&sb, s); free(s); break; }
            if (callee->kind == ND_IDENT && strcmp(callee->str, "error") == 0) {
                char *m = gen_expr(e->list.items[0]);
                sb_appendf(&sb, "((x_error){ .has_error = true, .message = %s })", m);
                free(m);
                break;
            }
            if (callee->kind == ND_IDENT) {
                Symbol *sym = (Symbol *)e->sema_ref;
                char *fn = sym && sym->is_method ? mangle_method(sym->owner_struct, sym->name) : mangle_fn(callee->str);
                char *args = gen_call_args(e, 0);
                sb_appendf(&sb, "%s(%s)", fn, args);
                free(fn); free(args);
                break;
            }
            if (callee->kind == ND_NS_ACCESS) { char *c = gen_ns_call(e); sb_append(&sb, c); free(c); break; }
            if (callee->kind == ND_FIELD_ACCESS && e->ival > 0) {
                /* interface method call: look the method up in the vtable */
                Symbol *sig = (Symbol *)e->sema_ref;
                int iid = (int)((e->ival - 1) / 4096), idx = (int)((e->ival - 1) % 4096);
                char *base = gen_expr(callee->a);
                char *obj = fresh_tmp("o");
                char *ret = c_type(sig->ret_type ? sig->ret_type : type_prim(T_VOID));
                StrBuf ptys; sb_init(&ptys); sb_append(&ptys, "void*");
                StrBuf args; sb_init(&args); sb_append(&args, obj);
                for (size_t i = 0; i < e->list.len; i++) {
                    char *pt = c_type(sig->param_types.items[i]);
                    sb_appendf(&ptys, ", %s", pt); free(pt);
                    char *a = gen_expr(e->list.items[i]);
                    sb_appendf(&args, ", %s", a); free(a);
                }
                sb_appendf(&sb, "({ void *%s = (void*)(%s); ((%s (*)(%s))x_vt_lookup(%s, %d)[%d])(%s); })",
                           obj, base, ret, ptys.data, obj, iid, idx, args.data);
                free(base); free(obj); free(ret); sb_free(&ptys); sb_free(&args);
                break;
            }
            if (callee->kind == ND_FIELD_ACCESS) {
                Symbol *me = (Symbol *)e->sema_ref;
                char *base = gen_struct_base(callee->a);
                char *fn = mangle_method(me->owner_struct, me->name);
                StrBuf args; sb_init(&args);
                sb_append(&args, base);
                for (size_t i = 0; i < e->list.len; i++) {
                    sb_append(&args, ", ");
                    char *a = gen_expr(e->list.items[i]);
                    sb_append(&args, a);
                    free(a);
                }
                sb_appendf(&sb, "%s(%s)", fn, args.data);
                free(fn); free(base); sb_free(&args);
                break;
            }
            sb_append(&sb, "0 /* unsupported call */");
            break;
        }

        case ND_INDEX: {
            Type *base_t = type_resolve(e->a->sema_type);
            char *base = gen_expr(e->a);
            char *idx = gen_expr(e->b);
            if (base_t->tag == T_STRING) {
                sb_appendf(&sb, "((uint8_t)(%s).data[%s])", base, idx);
            } else {
                ElemKind ek = elem_kind(base_t->elem);
                const char *suf = ek == EK_INT ? "i" : ek == EK_FLOAT ? "f" : "p";
                char raw[512]; snprintf(raw, sizeof(raw), "xstd_array_get_%s(%s, %s)", suf, base, idx);
                if (ek == EK_PTR) { char *u = unbox_ptr_result(raw, base_t->elem); sb_append(&sb, u); free(u); }
                else sb_append(&sb, raw);
            }
            free(base); free(idx);
            break;
        }

        case ND_FIELD_ACCESS: {
            char *base = gen_struct_base(e->a);
            char *f = mangle_field(e->str);
            sb_appendf(&sb, "%s->%s", base, f);
            free(base); free(f);
            break;
        }

        case ND_NS_ACCESS: {
            /* enum variant reference, e.g. Color::Red */
            Symbol *base_sym = (Symbol *)e->a->sema_ref;
            char *en = mangle_enum(base_sym->name);
            sb_appendf(&sb, "%s_%s", en, e->str);
            free(en);
            break;
        }

        default:
            sb_append(&sb, "0 /* unhandled expr */");
            break;
    }
    return sb_take(&sb);
}

/* ==================== statement codegen ==================== */

static void indent_str(StrBuf *out, int n) { for (int i = 0; i < n; i++) sb_append(out, "    "); }

static void gen_block(StrBuf *out, Node *block, int indent);

static void gen_stmt(StrBuf *out, Node *s, int indent) {
    indent_str(out, indent);
    switch (s->kind) {
        case ND_LET: {
            char *ct = c_type(s->sema_type);
            char *v = mangle_var(s->str);
            char *init = gen_expr(s->a);
            sb_appendf(out, "%s %s = %s;\n", ct, v, init);
            free(ct); free(v); free(init);
            break;
        }
        case ND_ASSIGN: {
            /* a[i] = v: array elements are not C lvalues (they live in a
             * runtime-managed buffer), so lower to xstd_array_set_*. */
            if (s->a->kind == ND_INDEX && s->a->a->sema_type &&
                type_resolve((Type *)s->a->a->sema_type)->tag == T_ARRAY) {
                Type *arr_t = type_resolve((Type *)s->a->a->sema_type);
                ElemKind ek = elem_kind(arr_t->elem);
                const char *suf = ek == EK_INT ? "i" : ek == EK_FLOAT ? "f" : "p";
                char *base = gen_expr(s->a->a);
                char *idx = gen_expr(s->a->b);
                char *rv = NULL;
                if (strcmp(s->str, "=") == 0) {
                    rv = ek == EK_PTR ? box_ptr_arg(s->b) : gen_expr(s->b);
                } else {
                    char *cur = gen_expr(s->a);
                    char *r = gen_expr(s->b);
                    StrBuf v; sb_init(&v);
                    if (arr_t->elem && type_resolve(arr_t->elem)->tag == T_STRING && strcmp(s->str, "+=") == 0) {
                        sb_appendf(&v, "(void*)xstd_box_string(xstd_string_concat(%s, %s))", cur, r);
                    } else {
                        char op[3] = { s->str[0], 0, 0 };
                        sb_appendf(&v, "(%s %s %s)", cur, op, r);
                    }
                    rv = sb_take(&v);
                    free(cur); free(r);
                }
                sb_appendf(out, "xstd_array_set_%s(%s, %s, %s);\n", suf, base, idx, rv);
                free(base); free(idx); free(rv);
                break;
            }
            char *lv = gen_expr(s->a);
            Type *lt = type_resolve(s->a->sema_type);
            if (strcmp(s->str, "+=") == 0 && lt->tag == T_STRING) {
                char *rv = gen_expr(s->b);
                sb_appendf(out, "%s = xstd_string_concat(%s, %s);\n", lv, lv, rv);
                free(rv);
            } else {
                char *rv = gen_expr(s->b);
                sb_appendf(out, "%s %s %s;\n", lv, s->str, rv);
                free(rv);
            }
            free(lv);
            break;
        }
        case ND_EXPR_STMT: {
            char *v = gen_expr(s->a);
            sb_appendf(out, "(void)(%s);\n", v);
            free(v);
            break;
        }
        case ND_IF: {
            char *c = gen_expr(s->a);
            sb_appendf(out, "if (%s) {\n", c);
            free(c);
            gen_block(out, s->b, indent + 1);
            indent_str(out, indent); sb_append(out, "}\n");
            if (s->c) {
                indent_str(out, indent); sb_append(out, "else ");
                if (s->c->kind == ND_IF) {
                    /* re-emit inline without duplicate indent/newline noise */
                    StrBuf tmp; sb_init(&tmp);
                    gen_stmt(&tmp, s->c, 0);
                    sb_append(out, tmp.data);
                    sb_free(&tmp);
                } else {
                    sb_append(out, "{\n");
                    gen_block(out, s->c, indent + 1);
                    indent_str(out, indent); sb_append(out, "}\n");
                }
            }
            break;
        }
        case ND_FOR_COND: {
            char *c = gen_expr(s->a);
            sb_appendf(out, "while (%s) {\n", c);
            free(c);
            gen_block(out, s->b, indent + 1);
            indent_str(out, indent); sb_append(out, "}\n");
            break;
        }
        case ND_FOR_IN: {
            Type *it_t = type_resolve(s->a->sema_type);
            char *it_c = gen_expr(s->a);
            char *itmp = fresh_tmp("it");
            char *ii = fresh_tmp("i");
            char *v = mangle_var(s->str);
            sb_append(out, "{\n");
            if (it_t->tag == T_STRING) {
                indent_str(out, indent + 1); sb_appendf(out, "x_string %s = %s;\n", itmp, it_c);
                indent_str(out, indent + 1); sb_appendf(out, "for (int64_t %s = 0; %s < %s.len; %s++) {\n", ii, ii, itmp, ii);
                indent_str(out, indent + 2); sb_appendf(out, "uint8_t %s = (uint8_t)%s.data[%s];\n", v, itmp, ii);
            } else {
                indent_str(out, indent + 1); sb_appendf(out, "x_array* %s = %s;\n", itmp, it_c);
                indent_str(out, indent + 1); sb_appendf(out, "for (int64_t %s = 0; %s < %s->len; %s++) {\n", ii, ii, itmp, ii);
                Type *elem_t = it_t->elem;
                ElemKind ek = elem_kind(elem_t);
                const char *suf = ek == EK_INT ? "i" : ek == EK_FLOAT ? "f" : "p";
                char *ct = c_type(elem_t);
                char raw[512]; snprintf(raw, sizeof(raw), "xstd_array_get_%s(%s, %s)", suf, itmp, ii);
                indent_str(out, indent + 2);
                if (ek == EK_PTR) { char *u = unbox_ptr_result(raw, elem_t); sb_appendf(out, "%s %s = %s;\n", ct, v, u); free(u); }
                else sb_appendf(out, "%s %s = %s;\n", ct, v, raw);
                free(ct);
            }
            free(it_c);
            gen_block(out, s->b, indent + 2);
            indent_str(out, indent + 1); sb_append(out, "}\n");
            indent_str(out, indent); sb_append(out, "}\n");
            free(itmp); free(ii); free(v);
            break;
        }
        case ND_BREAK: sb_append(out, "break;\n"); break;
        case ND_CONTINUE: sb_append(out, "continue;\n"); break;
        case ND_RETURN: {
            if (s->a) {
                char *v = gen_expr(s->a);
                sb_appendf(out, "return %s;\n", v);
                free(v);
            } else {
                sb_append(out, "return;\n");
            }
            break;
        }
        default:
            sb_append(out, "/* unhandled statement */\n");
            break;
    }
}

static void gen_block(StrBuf *out, Node *block, int indent) {
    for (size_t i = 0; i < block->list.len; i++) gen_stmt(out, block->list.items[i], indent);
}

/* ==================== declarations ==================== */

static void gen_fn_params(StrBuf *out, Symbol *fn) {
    bool first = true;
    if (fn->is_method) {
        char *st = mangle_struct(fn->owner_struct);
        sb_appendf(out, "%s* self", st);
        free(st);
        first = false;
    }
    for (size_t i = 0; i < fn->param_names.len; i++) {
        if (!first) sb_append(out, ", ");
        first = false;
        char *ct = c_type(fn->param_types.items[i]);
        char *v = mangle_var(fn->param_names.items[i]);
        sb_appendf(out, "%s %s", ct, v);
        free(ct); free(v);
    }
    if (first) sb_append(out, "void");
}

static void gen_fn_signature(StrBuf *out, Symbol *fn) {
    char *ret = c_type(fn->ret_type);
    char *name = fn->is_method ? mangle_method(fn->owner_struct, fn->name) : mangle_fn(fn->name);
    sb_appendf(out, "%s %s(", ret, name);
    gen_fn_params(out, fn);
    sb_append(out, ")");
    free(ret); free(name);
}

static void gen_fn_body(StrBuf *out, Symbol *fn) {
    gen_fn_signature(out, fn);
    sb_append(out, " {\n");
    gen_block(out, fn->fn_node->a, 1);
    char *def = default_value_expr(fn->ret_type);
    if (def) { sb_appendf(out, "    return %s;\n", def); free(def); }
    sb_append(out, "}\n\n");
}

static void gen_struct(StrBuf *out, StructInfo *si) {
    char *name = mangle_struct(si->name);
    sb_appendf(out, "extern const x_typeinfo %s_typeinfo;\n", name);
    sb_appendf(out, "struct %s {\n    const x_typeinfo *__t; /* must stay the first member (interface dispatch) */\n", name);
    for (size_t i = 0; i < si->field_names.len; i++) {
        char *ct = c_type(si->field_types.items[i]);
        char *f = mangle_field(si->field_names.items[i]);
        sb_appendf(out, "    %s %s;\n", ct, f);
        free(ct); free(f);
    }
    sb_appendf(out, "};\n\n");

    char *ctor = mangle_ctor(si->name);
    sb_appendf(out, "%s* %s(", name, ctor);
    for (size_t i = 0; i < si->field_names.len; i++) {
        if (i) sb_append(out, ", ");
        char *ct = c_type(si->field_types.items[i]);
        char *f = mangle_field(si->field_names.items[i]);
        sb_appendf(out, "%s %s", ct, f);
        free(ct); free(f);
    }
    if (si->field_names.len == 0) sb_append(out, "void");
    sb_appendf(out, ") {\n    %s* self = (%s*)xrt_alloc(sizeof(%s));\n", name, name, name);
    sb_appendf(out, "    self->__t = &%s_typeinfo;\n", name);
    for (size_t i = 0; i < si->field_names.len; i++) {
        char *f = mangle_field(si->field_names.items[i]);
        sb_appendf(out, "    self->%s = %s;\n", f, f);
        free(f);
    }
    sb_append(out, "    return self;\n}\n\n");
    free(ctor);
    free(name);
}

static void collect_c_includes(SemaResult *sema, StrBuf *out) {
    for (size_t i = 0; i < sema->c_headers.len; i++) {
        sb_appendf(out, "#include <%s>\n", (char *)sema->c_headers.items[i]);
    }
}

static void collect_std_includes(SemaResult *sema, StrBuf *out) {
    /* array<T>/map<K,V> literals and string `+` concatenation are core
     * language features usable with no explicit @import (see
     * tcc_backend.c, which links their .c files unconditionally for the
     * same reason) - so their headers are always included too. */
    sb_append(out, "#include \"std_array.h\"\n#include \"std_map.h\"\n#include \"std_string.h\"\n");
    for (size_t i = 0; i < sema->used_std_modules.len; i++) {
        const char *name = sema->used_std_modules.items[i];
        if (strcmp(name, "array") == 0 || strcmp(name, "map") == 0 || strcmp(name, "string") == 0) continue;
        sb_appendf(out, "#include \"std_%s.h\"\n", name);
    }
}

char *codegen_generate(SemaResult *sema) {
    StrBuf out; sb_init(&out);

    sb_append(&out, "/* Generated by the X compiler. Do not edit by hand. */\n");
    sb_append(&out, "#include <stdint.h>\n#include <stdbool.h>\n#include <stddef.h>\n#include <string.h>\n");
    sb_append(&out, "#include <stdlib.h>\n#include \"xruntime.h\"\n");
    collect_std_includes(sema, &out);
    collect_c_includes(sema, &out);
    sb_append(&out, "\n");

    /* forward declare every struct type first (fields that reference other
     * structs, directly or via pointer, then always compile regardless of
     * declaration order). */
    for (size_t i = 0; i < sema->structs.len; i++) {
        StructInfo *si = sema->structs.items[i];
        char *name = mangle_struct(si->name);
        sb_appendf(&out, "typedef struct %s %s;\n", name, name);
        free(name);
    }
    sb_append(&out, "\n");

    for (size_t i = 0; i < sema->enums.len; i++) {
        Symbol *en = sema->enums.items[i];
        char *ename = mangle_enum(en->name);
        sb_appendf(&out, "typedef enum {\n");
        for (size_t j = 0; j < en->enum_variants.len; j++) {
            sb_appendf(&out, "    %s_%s%s\n", ename, (char *)en->enum_variants.items[j], j + 1 < en->enum_variants.len ? "," : "");
        }
        sb_appendf(&out, "} %s;\n\n", ename);
        free(ename);
    }

    for (size_t i = 0; i < sema->structs.len; i++) gen_struct(&out, sema->structs.items[i]);

    /* forward declare all functions/methods so call order never matters */
    for (size_t i = 0; i < sema->functions.len; i++) {
        gen_fn_signature(&out, sema->functions.items[i]);
        sb_append(&out, ";\n");
    }
    sb_append(&out, "\n");

    /* interface vtables + per-struct type info */
    for (size_t i = 0; i < sema->structs.len; i++) {
        StructInfo *si = sema->structs.items[i];
        char *sname = mangle_struct(si->name);
        StrBuf maps; sb_init(&maps);
        for (size_t k = 0; k < si->conformances.len; k++) {
            const char *iname = si->conformances.items[k];
            int iid = -1; Symbol *isym = NULL;
            for (size_t q = 0; q < sema->interfaces.len; q++) {
                Symbol *cand = sema->interfaces.items[q];
                if (strcmp(cand->name, iname) == 0) { iid = (int)q; isym = cand; break; }
            }
            if (iid < 0) continue; /* traits have no vtable */
            sb_appendf(&out, "static void *const %s_vt%d[] = {", sname, iid);
            for (size_t j = 0; j < isym->method_sigs.len; j++) {
                Symbol *want = isym->method_sigs.items[j];
                char *mn = mangle_method(si->name, want->name);
                sb_appendf(&out, "%s(void*)%s", j ? ", " : "", mn);
                free(mn);
            }
            if (isym->method_sigs.len == 0) sb_append(&out, "0");
            sb_append(&out, "};\n");
            sb_appendf(&maps, "{%d, %s_vt%d}, ", iid, sname, iid);
        }
        sb_appendf(&out, "static const x_ifacemap %s_ifaces[] = { %s{0, 0} };\n", sname, maps.data);
        sb_appendf(&out, "const x_typeinfo %s_typeinfo = { \"%s\", %s_ifaces };\n\n", sname, si->name, sname);
        sb_free(&maps); free(sname);
    }

    /* thread trampolines for `spawn f(args)` */
    for (size_t i = 0; i < sema->spawns.len; i++) {
        Node *sp = sema->spawns.items[i];
        sp->ival = (long long)i;
        Node *call = sp->a;
        Symbol *fs = (Symbol *)call->sema_ref;
        char *fname = mangle_fn(call->a->str);
        sb_appendf(&out, "typedef struct {\n");
        for (size_t k = 0; k < call->list.len; k++) {
            Type *pt = k < fs->param_types.len ? type_force_default(fs->param_types.items[k]) : type_prim(T_INT);
            char *ct = c_type(pt);
            sb_appendf(&out, "    %s a%zu;\n", ct, k);
            free(ct);
        }
        sb_appendf(&out, "    int unused_;\n} xspawn%zu_args;\n", i);
        sb_appendf(&out, "static void xspawn%zu_run(void *p_) {\n    xspawn%zu_args a = *(xspawn%zu_args *)p_;\n    free(p_);\n    (void)%s(", i, i, i, fname);
        for (size_t k = 0; k < call->list.len; k++) sb_appendf(&out, "%sa.a%zu", k ? ", " : "", k);
        sb_append(&out, ");\n}\n\n");
        free(fname);
    }

    /* globals */
    for (size_t i = 0; i < sema->globals.len; i++) {
        Symbol *g = sema->globals.items[i];
        g->owner_struct = xstrdup("@global"); /* marks this SYM_VAR as global for gen_expr's ND_IDENT case */
        char *ct = c_type(g->type);
        char *gn = mangle_global(g->name);
        sb_appendf(&out, "%s %s;\n", ct, gn);
        free(ct); free(gn);
    }
    sb_append(&out, "\nstatic void x_init_globals(void) {\n");
    for (size_t i = 0; i < sema->global_inits.len; i++) {
        Node *ln = sema->global_inits.items[i];
        char *gn = mangle_global(ln->str);
        char *v = gen_expr(ln->a);
        sb_appendf(&out, "    %s = %s;\n", gn, v);
        free(gn); free(v);
    }
    sb_append(&out, "}\n\n");

    for (size_t i = 0; i < sema->functions.len; i++) gen_fn_body(&out, sema->functions.items[i]);

    bool has_main = false;
    for (size_t i = 0; i < sema->functions.len; i++) {
        Symbol *fn = sema->functions.items[i];
        if (!fn->is_method && strcmp(fn->name, "main") == 0) has_main = true;
    }
    sb_append(&out, "int main(int argc, char** argv) {\n");
    sb_append(&out, "    xrt_set_args(argc, argv);\n");
    sb_append(&out, "    x_init_globals();\n");
    if (has_main) sb_append(&out, "    xfn_main();\n");
    sb_append(&out, "    return 0;\n}\n");

    return sb_take(&out);
}
