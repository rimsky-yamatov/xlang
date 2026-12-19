#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#endif
#include "sema.h"
#include <sys/stat.h>
#ifndef X_STAT_MACROS
#define X_STAT_MACROS
#if defined(_WIN32)
#ifndef S_ISDIR
#define S_ISDIR(m) (((m) & _S_IFMT) == _S_IFDIR)
#endif
#ifndef S_ISREG
#define S_ISREG(m) (((m) & _S_IFMT) == _S_IFREG)
#endif
#endif
#endif
#include "builtins.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

/* ==================== scopes ==================== */

Scope *scope_new(Scope *parent) {
    Scope *s = xmalloc(sizeof(Scope));
    s->parent = parent;
    pv_init(&s->symbols);
    pv_init(&s->keys);
    return s;
}
Symbol *scope_lookup_local(Scope *s, const char *name) {
    for (size_t i = 0; i < s->symbols.len; i++) {
        if (strcmp((char *)s->keys.items[i], name) == 0) return s->symbols.items[i];
    }
    return NULL;
}
Symbol *scope_lookup(Scope *s, const char *name) {
    while (s) {
        Symbol *sym = scope_lookup_local(s, name);
        if (sym) return sym;
        s = s->parent;
    }
    return NULL;
}
void scope_define(Scope *s, Symbol *sym) { pv_push(&s->symbols, sym); pv_push(&s->keys, sym->name); }
void scope_define_as(Scope *s, const char *key, Symbol *sym) { pv_push(&s->symbols, sym); pv_push(&s->keys, xstrdup(key)); }

static Symbol *sym_new(SymKind kind, const char *name) {
    Symbol *s = xmalloc(sizeof(Symbol));
    s->kind = kind;
    s->name = xstrdup(name);
    s->type = NULL;
    s->is_const = false;
    pv_init(&s->param_names);
    pv_init(&s->param_types);
    s->ret_type = NULL;
    s->is_method = false;
    s->owner_struct = NULL;
    s->fn_node = NULL;
    s->has_error_return = false;
    s->is_builtin = false;
    s->builtin_c_name = NULL;
    s->struct_info = NULL;
    pv_init(&s->enum_variants);
    pv_init(&s->method_sigs);
    s->is_generic = false;
    pv_init(&s->generic_params);
    pv_init(&s->instance_keys);
    pv_init(&s->instances);
    s->module_scope = NULL;
    s->is_c_module = false;
    s->c_header = NULL;
    s->std_module_name = NULL;
    return s;
}

/* ==================== module-level state for this compilation ==================== */

typedef struct {
    SemaResult *out;
    Scope *global;       /* registry of every declaration under its unique (qualified) name */
    Scope *cur;          /* scope of the module whose code is being processed */
    PtrVec mod_names;    /* module paths, parallel to mod_scopes */
    PtrVec mod_scopes;   /* Scope*: a module's own names (plain name -> symbol) */
} Mod;

/* The scope holding a module's names. The entry module ("" / NULL) lives in
 * the global scope itself; every other module gets its own scope. */
static Scope *mod_scope(Mod *m, const char *path) {
    if (!path || !*path) return m->global;
    for (size_t i = 0; i < m->mod_names.len; i++)
        if (strcmp((char *)m->mod_names.items[i], path) == 0) return m->mod_scopes.items[i];
    Scope *s = scope_new(m->global);
    pv_push(&m->mod_names, xstrdup(path));
    pv_push(&m->mod_scopes, s);
    return s;
}
static void use_module_of(Mod *m, Node *item) { m->cur = mod_scope(m, item ? item->mod : NULL); }

/* "geometry/shapes" + "Point" -> "geometry__shapes__Point" (unique C-safe name) */
static char *qualify_name(const char *path, const char *name) {
    StrBuf sb; sb_init(&sb);
    for (const char *c = path; *c; c++) {
        if (*c == '/') sb_append(&sb, "__"); else sb_append_char(&sb, *c);
    }
    sb_append(&sb, "__");
    sb_append(&sb, name);
    return sb_take(&sb);
}

/* make a declaration of a non-entry module visible under its plain name inside its module */
static void register_plain(Mod *m, Node *item, Symbol *sym) {
    if (item->plain && item->mod && *item->mod) scope_define_as(mod_scope(m, item->mod), item->plain, sym);
}

static Mod *g_conform_mod = NULL;
static bool sema_conforms(const char *struct_name, const char *iface_name) {
    if (!g_conform_mod) return false;
    Symbol *sym = scope_lookup(g_conform_mod->global, struct_name);
    if (!sym || sym->kind != SYM_STRUCT || !sym->struct_info) return false;
    StructInfo *si = sym->struct_info;
    for (size_t i = 0; i < si->conformances.len; i++)
        if (strcmp((char *)si->conformances.items[i], iface_name) == 0) return true;
    return false;
}

static int interface_index(Mod *m, const char *name) {
    for (size_t i = 0; i < m->out->interfaces.len; i++)
        if (strcmp(((Symbol *)m->out->interfaces.items[i])->name, name) == 0) return (int)i;
    return -1;
}

typedef struct {
    Type *fn_ret_type;
    StructInfo *current_struct; /* non-NULL while checking a method body */
    int loop_depth;             /* >0 while checking inside a for loop (break/continue) */
    Type *call_expect;          /* expected type handed from check_expr to check_call */
    Type *expect_type;          /* type the expression being checked is expected to have
                                   (let annotation, parameter, return); consumed by check_expr */
} CheckCtx;

static Type *type_expr_to_type(Mod *m, Node *te, const char *self_name);
static Type *instantiate_struct(Mod *m, Symbol *tmpl, Type **targs, size_t n, Node *at);
static const char *null_hint(Type *t);
static void check_block_narrowed(Mod *m, Node *block, Scope *parent, CheckCtx *ctx, Symbol *narrow);
static void tp_subst(Node *n, PtrVec *names, Type **binds);
static void mangle_type_into(StrBuf *sb, Type *t);
static bool is_generic_decl(Node *d) { return d->a && d->a->kind == ND_BLOCK && d->a->list.len > 0; }
static Type *check_expr(Mod *m, Node *e, Scope *sc, CheckCtx *ctx);
static void check_stmt(Mod *m, Node *s, Scope *sc, CheckCtx *ctx);
static void check_block(Mod *m, Node *block, Scope *parent, CheckCtx *ctx);

/* ==================== type expressions ==================== */

/* Finds the struct/enum/interface a type name refers to: `Point` in the
 * current module, or `alias::Point` through an imported module. */
static Symbol *lookup_type_symbol(Mod *m, const char *name) {
    const char *sep = strstr(name, "::");
    if (!sep) return scope_lookup(m->cur, name);
    char alias[256];
    size_t n = (size_t)(sep - name);
    if (n >= sizeof(alias)) return NULL;
    memcpy(alias, name, n); alias[n] = '\0';
    Symbol *am = scope_lookup(m->cur, alias);
    if (!am || am->kind != SYM_MODULE || !am->module_scope) return NULL;
    return scope_lookup_local(am->module_scope, sep + 2);
}

static Type *type_expr_to_type(Mod *m, Node *te, const char *self_name) {
    if (!te) return type_fresh_var();
    if (te->tek == TY_NAMED && strcmp(te->str, "Self") == 0) {
        return self_name ? type_struct_named(self_name) : type_prim(T_SELF);
    }
    switch (te->tek) {
        case TY_RESOLVED:
            return (Type *)te->sema_type;
        case TY_NULLABLE: {
            Type *inner = type_resolve(type_expr_to_type(m, te->a, self_name));
            if (inner->tag == T_NULLABLE) { diag_error(te->file, te->line, te->col, "'??T' is not a valid type; ?T is already nullable"); return inner; }
            if (inner->tag == T_UNKNOWN) return inner;
            if (!(inner->tag == T_STRUCT || inner->tag == T_INTERFACE || inner->tag == T_POINTER || inner->tag == T_ARRAY || inner->tag == T_MAP)) {
                diag_error(te->file, te->line, te->col, "?%s is not supported: a nullable type must wrap a struct, interface, pointer, array or map", type_display(inner));
                return inner;
            }
            return type_nullable(inner);
        }
        case TY_POINTER:
            return type_pointer(type_expr_to_type(m, te->a, self_name));
        case TY_GENERIC: {
            if (strcmp(te->str, "array") == 0) {
                if (te->list.len != 1) {
                    diag_error(te->file, te->line, te->col, "array<T> takes exactly one type argument");
                    return type_array(type_fresh_var());
                }
                return type_array(type_expr_to_type(m, te->list.items[0], self_name));
            }
            if (strcmp(te->str, "chan") == 0) {
                if (te->list.len != 1) {
                    diag_error(te->file, te->line, te->col, "chan<T> takes exactly one type argument");
                    return type_chan(type_fresh_var());
                }
                return type_chan(type_expr_to_type(m, te->list.items[0], self_name));
            }
            if (strcmp(te->str, "map") == 0) {
                if (te->list.len != 2) {
                    diag_error(te->file, te->line, te->col, "map<K,V> takes exactly two type arguments");
                    return type_map(type_prim(T_STRING), type_fresh_var());
                }
                return type_map(type_expr_to_type(m, te->list.items[0], self_name), type_expr_to_type(m, te->list.items[1], self_name));
            }
            Symbol *gs = lookup_type_symbol(m, te->str);
            if (gs && gs->kind == SYM_STRUCT && gs->is_generic) {
                if (te->list.len != gs->generic_params.len) {
                    diag_error(te->file, te->line, te->col, "struct '%s' takes %zu type argument%s but got %zu",
                               te->str, gs->generic_params.len, gs->generic_params.len == 1 ? "" : "s", te->list.len);
                    return type_prim(T_UNKNOWN);
                }
                Type **targs = xmalloc(sizeof(Type *) * te->list.len);
                for (size_t i = 0; i < te->list.len; i++) targs[i] = type_expr_to_type(m, te->list.items[i], self_name);
                return instantiate_struct(m, gs, targs, te->list.len, te);
            }
            diag_error(te->file, te->line, te->col, "unknown generic type '%s'", te->str);
            return type_prim(T_UNKNOWN);
        }
        case TY_NAMED: {
            Type *prim = type_lookup_primitive_name(te->str);
            if (prim) return prim;
            Symbol *sym = lookup_type_symbol(m, te->str);
            if (sym && sym->kind == SYM_STRUCT && sym->is_generic) {
                diag_error(te->file, te->line, te->col, "generic struct '%s' needs type arguments, e.g. %s<int>", te->str, te->str);
                return type_prim(T_UNKNOWN);
            }
            if (sym && sym->kind == SYM_STRUCT) return type_struct_named(sym->name);
            if (sym && sym->kind == SYM_ENUM) return type_enum_named(sym->name);
            if (sym && sym->kind == SYM_INTERFACE) return type_interface_named(sym->name);
            if (sym && sym->kind == SYM_TRAIT) {
                diag_error(te->file, te->line, te->col, "trait '%s' cannot be used as a type (it refers to Self); use an interface", te->str);
                return type_prim(T_UNKNOWN);
            }
            diag_error(te->file, te->line, te->col, "unknown type '%s'", te->str);
            return type_prim(T_UNKNOWN);
        }
        default:
            return type_fresh_var();
    }
}

/* ==================== return-kind pre-scan ====================
 * Syntactically determines whether a function body contains
 * `return error(...)` and/or `return <value>` so we can pick the right
 * inferred return type before checking any call sites. */

static bool call_is_error_ctor(Node *e) {
    return e && e->kind == ND_CALL && e->a && e->a->kind == ND_IDENT &&
           strcmp(e->a->str, "error") == 0;
}

static void prescan_stmt(Node *s, bool *has_val, bool *has_err);
static void prescan_block(Node *b, bool *has_val, bool *has_err) {
    if (!b) return;
    for (size_t i = 0; i < b->list.len; i++) prescan_stmt(b->list.items[i], has_val, has_err);
}
static void prescan_stmt(Node *s, bool *has_val, bool *has_err) {
    if (!s) return;
    switch (s->kind) {
        case ND_RETURN:
            if (s->a) { if (call_is_error_ctor(s->a)) *has_err = true; else *has_val = true; }
            return;
        case ND_IF:
            prescan_block(s->b, has_val, has_err);
            if (s->c) { if (s->c->kind == ND_IF) prescan_stmt(s->c, has_val, has_err); else prescan_block(s->c, has_val, has_err); }
            return;
        case ND_FOR_COND: case ND_FOR_IN:
            prescan_block(s->b, has_val, has_err);
            return;
        default:
            return;
    }
}

/* ==================== struct/enum/interface/trait/fn declaration ==================== */

static Symbol *declare_fn_signature(Mod *m, Node *fn, const char *self_name) {
    Symbol *sym = sym_new(SYM_FN, fn->str);
    sym->is_method = fn->bval;
    sym->owner_struct = fn->str2 ? xstrdup(fn->str2) : NULL;
    sym->fn_node = fn;
    for (size_t i = 0; i < fn->list.len; i++) {
        Node *p = fn->list.items[i];
        pv_push(&sym->param_names, xstrdup(p->str));
        Type *pt = p->type_ann ? type_expr_to_type(m, p->type_ann, self_name) : type_fresh_var();
        pv_push(&sym->param_types, pt);
    }
    if (fn->type_ann) {
        sym->ret_type = type_expr_to_type(m, fn->type_ann, self_name);
        if (fn->a) {
            bool hv = false, he = false;
            prescan_block(fn->a, &hv, &he);
            sym->has_error_return = he;
            if (he) {
                diag_error(fn->file, fn->line, fn->col,
                    "function '%s' has an explicit return type but also uses `return error(...)`; "
                    "this draft implementation does not yet support mixing a declared return type "
                    "with error returns in the same function", fn->str);
            }
        }
    } else if (fn->a) {
        bool hv = false, he = false;
        prescan_block(fn->a, &hv, &he);
        sym->has_error_return = he;
        if (hv) sym->ret_type = type_fresh_var();
        else if (he) sym->ret_type = type_prim(T_ERROR_T);
        else sym->ret_type = type_prim(T_VOID);
    } else {
        /* signature only (interface/trait method), no body to inspect */
        sym->ret_type = type_prim(T_VOID);
    }
    return sym;
}

static void declare_struct_shell(Mod *m, Node *sd) {
    if (scope_lookup_local(m->global, sd->str)) {
        diag_error(sd->file, sd->line, sd->col, "'%s' is already declared", sd->str);
        return;
    }
    Symbol *sym = sym_new(SYM_STRUCT, sd->str);
    StructInfo *si = xmalloc(sizeof(StructInfo));
    si->name = xstrdup(sd->str);
    pv_init(&si->field_names);
    pv_init(&si->field_types);
    pv_init(&si->methods);
    pv_init(&si->conformances);
    si->decl_node = sd;
    si->generic_of = NULL; si->targs = NULL; si->ntargs = 0;
    sym->struct_info = si;
    scope_define(m->global, sym);
    pv_push(&m->out->structs, si);
}

static void fill_struct_body(Mod *m, Node *sd) {
    Symbol *sym = scope_lookup_local(m->global, sd->str);
    if (!sym || sym->kind != SYM_STRUCT) return;
    StructInfo *si = sym->struct_info;
    for (size_t i = 0; i < sd->list2.len; i++) {
        Node *iface = sd->list2.items[i];
        pv_push(&si->conformances, xstrdup(iface->str));
    }
    for (size_t i = 0; i < sd->list.len; i++) {
        Node *member = sd->list.items[i];
        if (member->kind == ND_FIELD_DECL) {
            pv_push(&si->field_names, xstrdup(member->str));
            pv_push(&si->field_types, type_expr_to_type(m, member->type_ann, NULL));
        } else { /* ND_FN_DECL, a method */
            Symbol *mfn = declare_fn_signature(m, member, sd->str);
            pv_push(&si->methods, mfn);
            pv_push(&m->out->functions, mfn);
        }
    }
}

static void fill_iface_or_trait(Mod *m, Node *decl) {
    Symbol *sym = scope_lookup_local(m->global, decl->str);
    if (!sym) return;
    for (size_t i = 0; i < decl->list.len; i++) {
        Symbol *sig = declare_fn_signature(m, decl->list.items[i], NULL);
        pv_push(&sym->method_sigs, sig);
    }
}

/* struct S : Iface names the interface as written in S's module; store the
 * interface's unique (qualified) name so every later comparison agrees. */
static void fixup_conformances(Mod *m, StructInfo *si) {
    Scope *ms = mod_scope(m, si->decl_node ? si->decl_node->mod : NULL);
    for (size_t i = 0; i < si->conformances.len; i++) {
        Symbol *isym = scope_lookup(ms, (char *)si->conformances.items[i]);
        if (isym && (isym->kind == SYM_INTERFACE || isym->kind == SYM_TRAIT)) si->conformances.items[i] = isym->name;
    }
}

static void check_conformance(Mod *m, Node *sd) {
    Symbol *sym = scope_lookup_local(m->global, sd->str);
    if (!sym) return;
    StructInfo *si = sym->struct_info;
    for (size_t i = 0; i < si->conformances.len; i++) {
        char *iface_name = si->conformances.items[i];
        Symbol *iface = scope_lookup(m->global, iface_name);
        if (!iface || (iface->kind != SYM_INTERFACE && iface->kind != SYM_TRAIT)) {
            diag_error(sd->file, sd->line, sd->col, "'%s' is not an interface or trait", iface_name);
            continue;
        }
        for (size_t j = 0; j < iface->method_sigs.len; j++) {
            Symbol *want = iface->method_sigs.items[j];
            bool found = false;
            for (size_t k = 0; k < si->methods.len; k++) {
                Symbol *have = si->methods.items[k];
                if (strcmp(have->name, want->name) == 0 && have->param_types.len == want->param_types.len) {
                    found = true;
                    break;
                }
            }
            if (!found) {
                diag_error(sd->file, sd->line, sd->col,
                           "struct '%s' declares conformance to '%s' but does not implement method '%s'",
                           sd->str, iface_name, want->name);
            }
        }
    }
}


static bool g_pass2_done = false;
static PtrVec g_pending_conformance; /* Node* instances created before interface signatures exist */

/* Struct templates: `struct Stack<T> { ... }` is instantiated once per
 * distinct list of type arguments (Stack<int> becomes the struct Stack__int). */
static Type *instantiate_struct(Mod *m, Symbol *tmpl, Type **targs, size_t n, Node *at) {
    (void)at;
    StrBuf key; sb_init(&key);
    sb_append(&key, tmpl->name);
    for (size_t i = 0; i < n; i++) { sb_append(&key, "__"); mangle_type_into(&key, targs[i]); }
    Symbol *existing = scope_lookup_local(m->global, key.data);
    if (existing) { Type *t = type_struct_named(key.data); sb_free(&key); return t; }

    Node *clone = node_clone(tmpl->fn_node);
    clone->str = xstrdup(key.data);
    clone->a = NULL;                       /* the instance has no type parameters */
    for (size_t i = 0; i < clone->list.len; i++) {
        Node *member = clone->list.items[i];
        if (member->kind == ND_FN_DECL) member->str2 = xstrdup(key.data); /* methods belong to the instance */
    }
    tp_subst(clone, &tmpl->generic_params, targs);
    Scope *saved_cur = m->cur;
    m->cur = mod_scope(m, tmpl->fn_node->mod);   /* the template's names, not the caller's */
    declare_struct_shell(m, clone);
    Symbol *isym = scope_lookup_local(m->global, key.data);
    if (isym && isym->struct_info) {
        isym->struct_info->generic_of = tmpl;
        isym->struct_info->targs = targs;
        isym->struct_info->ntargs = n;
    }
    fill_struct_body(m, clone);
    if (g_pass2_done) {
        Symbol *csym = scope_lookup_local(m->global, key.data);
        if (csym && csym->struct_info) fixup_conformances(m, csym->struct_info);
        check_conformance(m, clone);
    } else pv_push(&g_pending_conformance, clone);
    m->cur = saved_cur;
    Type *t = type_struct_named(key.data);
    sb_free(&key);
    return t;
}

/* ==================== expression checking ==================== */

static StructInfo *struct_info_for_type(Mod *m, Type *t) {
    t = type_resolve(t);
    /* `.` auto-dereferences pointers to structs, so p.x works for p: *P */
    if (t->tag == T_POINTER && t->elem) t = type_resolve(t->elem);
    if (t->tag != T_STRUCT) return NULL;
    Symbol *sym = scope_lookup(m->global, t->name);
    if (!sym || sym->kind != SYM_STRUCT) return NULL;
    return sym->struct_info;
}

static bool struct_has_field(StructInfo *si, const char *name, Type **out_type) {
    for (size_t i = 0; i < si->field_names.len; i++) {
        if (strcmp((char *)si->field_names.items[i], name) == 0) {
            if (out_type) *out_type = si->field_types.items[i];
            return true;
        }
    }
    return false;
}
static Symbol *struct_find_method(StructInfo *si, const char *name) {
    for (size_t i = 0; i < si->methods.len; i++) {
        Symbol *me = si->methods.items[i];
        if (strcmp(me->name, name) == 0) return me;
    }
    return NULL;
}

static Type *check_args_against(Mod *m, Node *call, PtrVec *param_types, const char *fname, Scope *sc, CheckCtx *ctx) {
    if (call->list.len != param_types->len) {
        diag_error(call->file, call->line, call->col,
                   "'%s' expects %zu argument%s but got %zu",
                   fname, param_types->len, param_types->len == 1 ? "" : "s", call->list.len);
    }
    size_t n = call->list.len < param_types->len ? call->list.len : param_types->len;
    for (size_t i = 0; i < n; i++) {
        Node *arg = call->list.items[i];
        Type *pt = param_types->items[i];
        ctx->expect_type = pt;
        Type *at = check_expr(m, arg, sc, ctx);
        if (!type_unify(pt, at)) {
            diag_error(arg->file, arg->line, arg->col,
                       "argument %zu to '%s': expected %s, found %s",
                       i + 1, fname, type_display(pt), type_display(at));
        }
    }
    /* still type-check extra/missing args as best-effort so later code doesn't crash */
    for (size_t i = n; i < call->list.len; i++) check_expr(m, call->list.items[i], sc, ctx);
    return NULL;
}

/* array<T>/map<K,V> and a few other generics need dispatch based on the
 * concrete type involved rather than a single fixed signature. */
static bool is_generic_module_call(Symbol *mod_sym, const char *member) {
    if (!mod_sym || !mod_sym->std_module_name) return false;
    const char *mn = mod_sym->std_module_name;
    if (strcmp(mn, "array") == 0) return true;
    if (strcmp(mn, "sync") == 0)
        return strcmp(member, "chan") == 0 || strcmp(member, "send") == 0 || strcmp(member, "recv") == 0 ||
               strcmp(member, "close") == 0 || strcmp(member, "drained") == 0 || strcmp(member, "wait") == 0;
    if (strcmp(mn, "map") == 0) return true;
    if (strcmp(mn, "io") == 0) return strcmp(member, "println") == 0 || strcmp(member, "print") == 0 || strcmp(member, "eprintln") == 0;
    if (strcmp(mn, "mem") == 0) return strcmp(member, "free") == 0;
    return false;
}

static Type *check_generic_call(Mod *m, Node *call, Symbol *mod_sym, const char *member, Scope *sc, CheckCtx *ctx) {
    const char *mn = mod_sym->std_module_name;
    PtrVec *args = &call->list;

    if (strcmp(mn, "sync") == 0) {
        if (strcmp(member, "chan") == 0) {
            if (args->len != 1) diag_error(call->file, call->line, call->col, "sync::chan(capacity) takes 1 argument");
            else { Type *ct = check_expr(m, args->items[0], sc, ctx); if (!type_is_integer(type_force_default(ct))) diag_error(call->file, call->line, call->col, "channel capacity must be an integer, found %s", type_display(ct)); }
            return type_chan(type_fresh_var());
        }
        if (args->len == 0) { diag_error(call->file, call->line, call->col, "std/sync::%s requires a channel argument", member); return type_prim(T_UNKNOWN); }
        Type *ch_t = type_resolve(check_expr(m, args->items[0], sc, ctx));
        if (ch_t->tag != T_CHAN) {
            diag_error(call->file, call->line, call->col, "std/sync::%s expects a chan<T>, found %s", member, type_display(ch_t));
            for (size_t i = 1; i < args->len; i++) check_expr(m, args->items[i], sc, ctx);
            return type_prim(T_UNKNOWN);
        }
        if (strcmp(member, "send") == 0) {
            if (args->len != 2) diag_error(call->file, call->line, call->col, "sync::send(chan, value) takes 2 arguments");
            else { Type *vt = check_expr(m, args->items[1], sc, ctx); if (!type_unify(ch_t->elem, vt)) diag_error(call->file, call->line, call->col, "cannot send %s on %s", type_display(vt), type_display(ch_t)); }
            return type_prim(T_VOID);
        }
        if (args->len != 1) diag_error(call->file, call->line, call->col, "sync::%s(chan) takes 1 argument", member);
        if (strcmp(member, "recv") == 0) return ch_t->elem;
        if (strcmp(member, "drained") == 0 || strcmp(member, "wait") == 0) return type_prim(T_BOOL);
        return type_prim(T_VOID); /* close */
    }

    if (strcmp(mn, "array") == 0) {
        if (strcmp(member, "new") == 0) {
            if (args->len != 0) diag_error(call->file, call->line, call->col, "array::new() takes no arguments");
            return type_array(type_fresh_var());
        }
        if (args->len == 0) { diag_error(call->file, call->line, call->col, "std/array::%s requires an array argument", member); return type_prim(T_UNKNOWN); }
        Type *arr_t = type_resolve(check_expr(m, args->items[0], sc, ctx));
        if (arr_t->tag != T_ARRAY) {
            diag_error(call->file, call->line, call->col, "std/array::%s expects an array, found %s", member, type_display(arr_t));
            for (size_t i = 1; i < args->len; i++) check_expr(m, args->items[i], sc, ctx);
            return type_prim(T_UNKNOWN);
        }
        Type *elem = arr_t->elem;
        if (strcmp(member, "push") == 0) {
            if (args->len != 2) diag_error(call->file, call->line, call->col, "array::push(arr, value) takes 2 arguments");
            else { Type *vt = check_expr(m, args->items[1], sc, ctx); if (!type_unify(elem, vt)) diag_error(call->file, call->line, call->col, "cannot push %s into %s", type_display(vt), type_display(arr_t)); }
            return type_prim(T_VOID);
        }
        if (strcmp(member, "pop") == 0) { if (args->len != 1) diag_error(call->file, call->line, call->col, "array::pop(arr) takes 1 argument"); return elem; }
        if (strcmp(member, "len") == 0) { if (args->len != 1) diag_error(call->file, call->line, call->col, "array::len(arr) takes 1 argument"); return type_prim(T_INT); }
        if (strcmp(member, "sort") == 0) {
            if (args->len != 1) diag_error(call->file, call->line, call->col, "array::sort(arr) takes 1 argument");
            if (!type_is_numeric(type_force_default(elem))) diag_error(call->file, call->line, call->col, "array::sort requires a numeric array (found %s)", type_display(arr_t));
            return type_prim(T_VOID);
        }
        if (strcmp(member, "get") == 0) {
            if (args->len != 2) diag_error(call->file, call->line, call->col, "array::get(arr, index) takes 2 arguments");
            else { Type *it = check_expr(m, args->items[1], sc, ctx); if (!type_is_integer(type_force_default(it))) diag_error(call->file, call->line, call->col, "array index must be an integer, found %s", type_display(it)); }
            return elem;
        }
        if (strcmp(member, "set") == 0) {
            if (args->len != 3) diag_error(call->file, call->line, call->col, "array::set(arr, index, value) takes 3 arguments");
            else {
                Type *it = check_expr(m, args->items[1], sc, ctx);
                if (!type_is_integer(type_force_default(it))) diag_error(call->file, call->line, call->col, "array index must be an integer, found %s", type_display(it));
                Type *vt = check_expr(m, args->items[2], sc, ctx);
                if (!type_unify(elem, vt)) diag_error(call->file, call->line, call->col, "cannot assign %s into %s", type_display(vt), type_display(arr_t));
            }
            return type_prim(T_VOID);
        }
        diag_error(call->file, call->line, call->col, "unknown std/array function '%s'", member);
        return type_prim(T_UNKNOWN);
    }

    if (strcmp(mn, "map") == 0) {
        if (strcmp(member, "new") == 0) {
            if (args->len != 0) diag_error(call->file, call->line, call->col, "map::new() takes no arguments");
            return type_map(type_prim(T_STRING), type_fresh_var());
        }
        if (args->len == 0) { diag_error(call->file, call->line, call->col, "std/map::%s requires a map argument", member); return type_prim(T_UNKNOWN); }
        Type *map_t = type_resolve(check_expr(m, args->items[0], sc, ctx));
        if (map_t->tag != T_MAP) {
            diag_error(call->file, call->line, call->col, "std/map::%s expects a map, found %s", member, type_display(map_t));
            for (size_t i = 1; i < args->len; i++) check_expr(m, args->items[i], sc, ctx);
            return type_prim(T_UNKNOWN);
        }
        Type *val = map_t->elem;
        if (strcmp(member, "set") == 0) {
            if (args->len != 3) diag_error(call->file, call->line, call->col, "map::set(map, key, value) takes 3 arguments");
            else {
                Type *kt = check_expr(m, args->items[1], sc, ctx);
                if (!type_unify(kt, type_prim(T_STRING))) diag_error(call->file, call->line, call->col, "map keys must be strings, found %s", type_display(kt));
                Type *vt = check_expr(m, args->items[2], sc, ctx);
                if (!type_unify(val, vt)) diag_error(call->file, call->line, call->col, "cannot store %s in %s", type_display(vt), type_display(map_t));
            }
            return type_prim(T_VOID);
        }
        if (strcmp(member, "get") == 0) {
            if (args->len != 2) diag_error(call->file, call->line, call->col, "map::get(map, key) takes 2 arguments");
            else { Type *kt = check_expr(m, args->items[1], sc, ctx); if (!type_unify(kt, type_prim(T_STRING))) diag_error(call->file, call->line, call->col, "map keys must be strings, found %s", type_display(kt)); }
            return val;
        }
        if (strcmp(member, "has") == 0) {
            if (args->len != 2) diag_error(call->file, call->line, call->col, "map::has(map, key) takes 2 arguments");
            else check_expr(m, args->items[1], sc, ctx);
            return type_prim(T_BOOL);
        }
        if (strcmp(member, "len") == 0) { if (args->len != 1) diag_error(call->file, call->line, call->col, "map::len(map) takes 1 argument"); return type_prim(T_INT); }
        diag_error(call->file, call->line, call->col, "unknown std/map function '%s'", member);
        return type_prim(T_UNKNOWN);
    }

    if (strcmp(mn, "io") == 0) {
        if (args->len != 1) { diag_error(call->file, call->line, call->col, "io::%s takes exactly 1 argument", member); return type_prim(T_VOID); }
        Type *at = type_force_default(check_expr(m, args->items[0], sc, ctx));
        if (!(at->tag == T_STRING || type_is_numeric(at) || at->tag == T_BOOL || at->tag == T_CHAR || at->tag == T_ENUM)) {
            diag_error(call->file, call->line, call->col, "io::%s does not support values of type %s", member, type_display(at));
        }
        return type_prim(T_VOID);
    }

    if (strcmp(mn, "mem") == 0) { /* free */
        if (args->len != 1) { diag_error(call->file, call->line, call->col, "mem::free takes exactly 1 argument"); return type_prim(T_VOID); }
        Type *at = type_resolve(check_expr(m, args->items[0], sc, ctx));
        if (at->tag != T_POINTER) diag_error(call->file, call->line, call->col, "mem::free expects a pointer, found %s", type_display(at));
        return type_prim(T_VOID);
    }

    diag_error(call->file, call->line, call->col, "unknown generic std function '%s::%s'", mn, member);
    return type_prim(T_UNKNOWN);
}

/* ---------- generic functions (monomorphization) ---------- */

/* Binds type parameters by matching a parameter's type expression against
 * the type of the argument passed for it. */
static void tp_bind(Node *te, Type *at, PtrVec *names, Type **binds) {
    if (!te) return;
    at = type_resolve(at);
    if (te->tek == TY_NAMED) {
        for (size_t i = 0; i < names->len; i++)
            if (strcmp((char *)names->items[i], te->str) == 0) { if (!binds[i]) binds[i] = at; return; }
        return;
    }
    if (te->tek == TY_POINTER) { if (at->tag == T_POINTER) tp_bind(te->a, at->elem, names, binds); return; }
    if (te->tek == TY_NULLABLE) { tp_bind(te->a, at->tag == T_NULLABLE ? at->elem : at, names, binds); return; }
    if (te->tek == TY_GENERIC) {
        if (strcmp(te->str, "chan") == 0 && at->tag == T_CHAN && te->list.len == 1)
            tp_bind(te->list.items[0], at->elem, names, binds);
        else if (strcmp(te->str, "array") == 0 && at->tag == T_ARRAY && te->list.len == 1)
            tp_bind(te->list.items[0], at->elem, names, binds);
        else if (strcmp(te->str, "map") == 0 && at->tag == T_MAP && te->list.len == 2) {
            tp_bind(te->list.items[0], at->key, names, binds);
            tp_bind(te->list.items[1], at->elem, names, binds);
        }
    }
}

/* Replaces every use of a type parameter inside a cloned function with
 * the concrete type it was instantiated with. */
static void tp_subst(Node *n, PtrVec *names, Type **binds) {
    if (!n) return;
    if (n->kind == ND_TYPE && n->tek == TY_NAMED && n->str) {
        for (size_t i = 0; i < names->len; i++)
            if (strcmp((char *)names->items[i], n->str) == 0) { n->tek = TY_RESOLVED; n->sema_type = binds[i]; return; }
    }
    tp_subst(n->a, names, binds); tp_subst(n->b, names, binds); tp_subst(n->c, names, binds);
    tp_subst(n->type_ann, names, binds);
    for (size_t i = 0; i < n->list.len; i++) tp_subst(n->list.items[i], names, binds);
    for (size_t i = 0; i < n->list2.len; i++) tp_subst(n->list2.items[i], names, binds);
}

static void mangle_type_into(StrBuf *sb, Type *t) {
    const char *d = type_display(t);
    for (const char *c = d; *c; c++) {
        bool ok = (*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9');
        sb_append_char(sb, ok ? *c : '_');
    }
}

static Type *check_generic_fn_call(Mod *m, Node *call, Symbol *gen, Scope *sc, CheckCtx *ctx) {
    Node *callee = call->a;
    Node *decl = gen->fn_node;
    size_t np = gen->generic_params.len;
    if (call->list.len != decl->list.len) {
        diag_error(call->file, call->line, call->col, "function '%s' takes %zu argument%s but got %zu",
                   gen->name, decl->list.len, decl->list.len == 1 ? "" : "s", call->list.len);
        for (size_t i = 0; i < call->list.len; i++) check_expr(m, call->list.items[i], sc, ctx);
        return type_prim(T_UNKNOWN);
    }
    Type **binds = xmalloc(sizeof(Type *) * (np ? np : 1));
    for (size_t i = 0; i < np; i++) binds[i] = NULL;
    for (size_t i = 0; i < call->list.len; i++) {
        Type *at = check_expr(m, call->list.items[i], sc, ctx);
        Node *p = decl->list.items[i];
        if (p->type_ann) tp_bind(p->type_ann, at, &gen->generic_params, binds);
    }
    for (size_t i = 0; i < np; i++) {
        if (!binds[i]) {
            diag_error(call->file, call->line, call->col, "cannot infer type parameter '%s' of '%s' from the arguments",
                       (char *)gen->generic_params.items[i], gen->name);
            free(binds);
            return type_prim(T_UNKNOWN);
        }
        binds[i] = type_force_default(binds[i]);
    }
    StrBuf key; sb_init(&key);
    sb_append(&key, gen->name);
    for (size_t i = 0; i < np; i++) { sb_append(&key, "__"); mangle_type_into(&key, binds[i]); }

    Symbol *inst = NULL;
    for (size_t i = 0; i < gen->instance_keys.len; i++)
        if (strcmp((char *)gen->instance_keys.items[i], key.data) == 0) { inst = gen->instances.items[i]; break; }
    if (!inst) {
        Node *clone = node_clone(decl);
        clone->str = xstrdup(key.data);
        pv_init(&clone->list2);          /* the instance has no type parameters */
        tp_subst(clone, &gen->generic_params, binds);
        Scope *saved_cur = m->cur;
        m->cur = mod_scope(m, decl->mod);
        inst = declare_fn_signature(m, clone, NULL);
        m->cur = saved_cur;
        scope_define(m->global, inst);
        pv_push(&m->out->functions, inst);   /* body is checked by the pass-3 loop */
        pv_push(&gen->instance_keys, xstrdup(key.data));
        pv_push(&gen->instances, inst);
    }
    callee->str = xstrdup(key.data);        /* codegen calls the instance by its mangled name */
    call->sema_ref = inst;
    check_args_against(m, call, &inst->param_types, gen->name, sc, ctx);
    sb_free(&key); free(binds);
    return inst->ret_type;
}

static Type *check_call(Mod *m, Node *call, Scope *sc, CheckCtx *ctx) {
    Type *call_expected = ctx->call_expect;   /* only meaningful for this call node */
    ctx->call_expect = NULL;
    Node *callee = call->a;

    if (callee->kind == ND_IDENT) {
        if (strcmp(callee->str, "error") == 0) {
            if (call->list.len != 1) diag_error(call->file, call->line, call->col, "error(message) takes exactly 1 argument");
            else { Type *mt = check_expr(m, call->list.items[0], sc, ctx); if (!type_unify(mt, type_prim(T_STRING))) diag_error(call->file, call->line, call->col, "error() expects a string message, found %s", type_display(mt)); }
            return type_prim(T_ERROR_T);
        }
        Symbol *sym = scope_lookup(sc, callee->str);
        if (sym && (sym->kind == SYM_FN || sym->kind == SYM_STRUCT) && strcmp(sym->name, callee->str) != 0)
            callee->str = xstrdup(sym->name);   /* a module's function/struct is called by its qualified name */
        if (!sym) { diag_error(callee->file, callee->line, callee->col, "undefined function or type '%s'", callee->str); for (size_t i=0;i<call->list.len;i++) check_expr(m, call->list.items[i], sc, ctx); return type_prim(T_UNKNOWN); }
        if (sym->kind == SYM_STRUCT && sym->is_generic) {
            /* Stack(...) of a generic struct: take the type arguments from the
             * expected type if it is an instance of this template, else infer
             * them from the field values. */
            size_t np = sym->generic_params.len;
            Type **targs = xmalloc(sizeof(Type *) * (np ? np : 1));
            for (size_t i = 0; i < np; i++) targs[i] = NULL;
            Type *ex = call_expected ? type_resolve(call_expected) : NULL;
            bool from_expected = false;
            if (ex && ex->tag == T_STRUCT) {
                Symbol *es = scope_lookup(m->global, ex->name);
                if (es && es->struct_info && es->struct_info->generic_of == sym) {
                    for (size_t i = 0; i < np; i++) targs[i] = es->struct_info->targs[i];
                    from_expected = true;
                }
            }
            if (!from_expected) {
                size_t fi = 0;
                for (size_t k = 0; k < sym->fn_node->list.len && fi < call->list.len; k++) {
                    Node *member = sym->fn_node->list.items[k];
                    if (member->kind != ND_FIELD_DECL) continue;
                    Type *at = check_expr(m, call->list.items[fi], sc, ctx);
                    tp_bind(member->type_ann, at, &sym->generic_params, targs);
                    fi++;
                }
                for (size_t i = 0; i < np; i++) {
                    if (!targs[i]) {
                        diag_error(call->file, call->line, call->col,
                                   "cannot infer type parameter '%s' of struct '%s'; annotate the variable, e.g. let s: %s<int> = ...",
                                   (char *)sym->generic_params.items[i], sym->name, sym->name);
                        free(targs);
                        return type_prim(T_UNKNOWN);
                    }
                    targs[i] = type_force_default(targs[i]);
                }
            }
            Type *inst_t = instantiate_struct(m, sym, targs, np, call);
            callee->str = xstrdup(inst_t->name);   /* from here on it is an ordinary struct */
            return check_call(m, call, sc, ctx);
        }
        if (sym->kind == SYM_STRUCT) {
            StructInfo *si = sym->struct_info;
            if (call->list.len != si->field_names.len) {
                diag_error(call->file, call->line, call->col, "struct '%s' takes %zu field value%s but got %zu",
                           sym->name, si->field_names.len, si->field_names.len == 1 ? "" : "s", call->list.len);
            }
            size_t n = call->list.len < si->field_names.len ? call->list.len : si->field_names.len;
            for (size_t i = 0; i < n; i++) {
                Node *arg = call->list.items[i];
                Type *at = check_expr(m, arg, sc, ctx);
                Type *ft = si->field_types.items[i];
                if (!type_unify(ft, at)) diag_error(arg->file, arg->line, arg->col, "field '%s.%s' expects %s, found %s",
                                                     sym->name, (char *)si->field_names.items[i], type_display(ft), type_display(at));
            }
            for (size_t i = n; i < call->list.len; i++) check_expr(m, call->list.items[i], sc, ctx);
            call->bval = true; /* marks: this ND_CALL is a struct construction */
            call->sema_ref = si;
            return type_struct_named(sym->name);
        }
        if (sym->kind == SYM_FN && sym->is_generic) return check_generic_fn_call(m, call, sym, sc, ctx);
        if (sym->kind == SYM_FN) {
            check_args_against(m, call, &sym->param_types, sym->name, sc, ctx);
            call->sema_ref = sym;
            return sym->ret_type;
        }
        diag_error(callee->file, callee->line, callee->col, "'%s' is not callable", callee->str);
        return type_prim(T_UNKNOWN);
    }

    if (callee->kind == ND_NS_ACCESS) {
        Node *base = callee->a;
        Type *base_t = check_expr(m, base, sc, ctx); (void)base_t;
        Symbol *mod_sym = (Symbol *)base->sema_ref;
        if (!mod_sym || mod_sym->kind != SYM_MODULE) {
            diag_error(callee->file, callee->line, callee->col, "'%s' is not a namespace", base->str ? base->str : "?");
            for (size_t i = 0; i < call->list.len; i++) check_expr(m, call->list.items[i], sc, ctx);
            return type_prim(T_UNKNOWN);
        }
        if (mod_sym->is_c_module) {
            /* raw C interop: best-effort - accept and check nothing about
             * argument types (we don't have C signatures), result is a
             * free type variable that adapts to whatever context expects. */
            for (size_t i = 0; i < call->list.len; i++) check_expr(m, call->list.items[i], sc, ctx);
            return type_fresh_var();
        }
        if (is_generic_module_call(mod_sym, callee->str)) {
            return check_generic_call(m, call, mod_sym, callee->str, sc, ctx);
        }
        Symbol *fn = scope_lookup_local(mod_sym->module_scope, callee->str);
        if (!fn) {
            diag_error(callee->file, callee->line, callee->col, "no function '%s' in '%s'", callee->str, mod_sym->name);
            for (size_t i = 0; i < call->list.len; i++) check_expr(m, call->list.items[i], sc, ctx);
            return type_prim(T_UNKNOWN);
        }
        if (!mod_sym->std_module_name && (fn->kind == SYM_STRUCT || fn->is_generic)) {
            /* geometry::Point(1, 2) / util::first(xs): treat it as an ordinary call of the
             * module's (qualified) name, which the global registry resolves */
            callee->kind = ND_IDENT;
            callee->str = xstrdup(fn->name);
            callee->a = NULL;
            return check_call(m, call, sc, ctx);
        }
        if (fn->kind != SYM_FN) {
            diag_error(callee->file, callee->line, callee->col, "'%s' in '%s' is not a function", callee->str, mod_sym->name);
            for (size_t i = 0; i < call->list.len; i++) check_expr(m, call->list.items[i], sc, ctx);
            return type_prim(T_UNKNOWN);
        }
        char qualified[256];
        snprintf(qualified, sizeof(qualified), "%s::%s", mod_sym->name, callee->str);
        check_args_against(m, call, &fn->param_types, qualified, sc, ctx);
        if (!mod_sym->std_module_name && strcmp(fn->name, callee->str) != 0) callee->str = xstrdup(fn->name);
        call->sema_ref = fn;
        return fn->ret_type;
    }

    if (callee->kind == ND_FIELD_ACCESS) {
        Node *base = callee->a;
        Type *base_t = type_resolve(check_expr(m, base, sc, ctx));
        if (base_t->tag == T_INTERFACE) {
            /* dynamic dispatch through the interface's vtable */
            Symbol *isym = scope_lookup(m->global, base_t->name);
            int iid = interface_index(m, base_t->name);
            for (size_t k = 0; isym && iid >= 0 && k < isym->method_sigs.len; k++) {
                Symbol *sig = isym->method_sigs.items[k];
                if (strcmp(sig->name, callee->str) != 0) continue;
                char qualified[256];
                snprintf(qualified, sizeof(qualified), "%s.%s", base_t->name, callee->str);
                check_args_against(m, call, &sig->param_types, qualified, sc, ctx);
                call->sema_ref = sig;
                call->ival = (long long)iid * 4096 + (long long)k + 1;
                return sig->ret_type;
            }
            diag_error(callee->file, callee->line, callee->col, "interface '%s' has no method '%s'", base_t->name, callee->str);
            for (size_t i = 0; i < call->list.len; i++) check_expr(m, call->list.items[i], sc, ctx);
            return type_prim(T_UNKNOWN);
        }
        StructInfo *si = struct_info_for_type(m, base_t);
        if (!si) {
            diag_error(callee->file, callee->line, callee->col, "cannot call method '%s' on non-struct type %s%s", callee->str, type_display(base_t), null_hint(base_t));
            for (size_t i = 0; i < call->list.len; i++) check_expr(m, call->list.items[i], sc, ctx);
            return type_prim(T_UNKNOWN);
        }
        Symbol *me = struct_find_method(si, callee->str);
        if (!me) {
            diag_error(callee->file, callee->line, callee->col, "struct '%s' has no method '%s'", si->name, callee->str);
            for (size_t i = 0; i < call->list.len; i++) check_expr(m, call->list.items[i], sc, ctx);
            return type_prim(T_UNKNOWN);
        }
        char qualified[256];
        snprintf(qualified, sizeof(qualified), "%s.%s", si->name, callee->str);
        check_args_against(m, call, &me->param_types, qualified, sc, ctx);
        call->sema_ref = me;
        return me->ret_type;
    }

    diag_error(callee->file, callee->line, callee->col, "expression is not callable");
    for (size_t i = 0; i < call->list.len; i++) check_expr(m, call->list.items[i], sc, ctx);
    return type_prim(T_UNKNOWN);
}

/* ---------- null safety helpers ---------- */

static const char *null_hint(Type *t) {
    return type_resolve(t)->tag == T_NULLABLE ? " (it may be null: test `!= null` first, use `x!`, or `x ?? fallback`)" : "";
}

/* cond is `x != null` / `x == null` (either order) for a nullable variable x. */
static Symbol *null_test(Scope *sc, Node *cond, bool *is_neq) {
    if (!cond || cond->kind != ND_BINARY || !cond->str) return NULL;
    bool neq = strcmp(cond->str, "!=") == 0, eq = strcmp(cond->str, "==") == 0;
    if (!neq && !eq) return NULL;
    Node *id = NULL;
    if (cond->a->kind == ND_IDENT && cond->b->kind == ND_NULL_LIT) id = cond->a;
    else if (cond->b->kind == ND_IDENT && cond->a->kind == ND_NULL_LIT) id = cond->b;
    if (!id) return NULL;
    Symbol *v = scope_lookup(sc, id->str);
    if (!v || v->kind != SYM_VAR || !v->type) return NULL;
    if (type_resolve(v->type)->tag != T_NULLABLE) return NULL;
    *is_neq = neq;
    return v;
}

/* A same-named variable whose type is the non-null inner type, for use in a
 * scope where the variable is known not to be null. */
static Symbol *narrowed_copy(Symbol *v) {
    Symbol *s = xmalloc(sizeof(Symbol));
    *s = *v;
    s->type = type_resolve(v->type)->elem;
    return s;
}

static bool block_terminates(Node *block) {
    if (!block || block->list.len == 0) return false;
    Node *last = block->list.items[block->list.len - 1];
    return last->kind == ND_RETURN || last->kind == ND_BREAK || last->kind == ND_CONTINUE;
}

static Type *check_binary(Mod *m, Node *e, Scope *sc, CheckCtx *ctx) {
    const char *op = e->str;
    Type *lt = check_expr(m, e->a, sc, ctx);
    Scope *rsc = sc;
    if (strcmp(op, "&&") == 0 || strcmp(op, "||") == 0) {
        /* `x != null && x.f` / `x == null || x.f`: x is non-null in the right operand */
        bool neq = false;
        Symbol *nv = null_test(sc, e->a, &neq);
        if (nv && ((strcmp(op, "&&") == 0) == neq)) { rsc = scope_new(sc); scope_define(rsc, narrowed_copy(nv)); }
    }
    Type *rt = check_expr(m, e->b, rsc, ctx);

    if (strcmp(op, "??") == 0) {
        Type *lr = type_resolve(lt);
        if (lr->tag != T_NULLABLE) {
            diag_error(e->file, e->line, e->col, "'?" "?' needs a nullable (?T) left operand, found %s", type_display(lr));
            return lt;
        }
        if (type_unify(lr->elem, rt)) return lr->elem;
        if (type_unify(lr, rt)) return lr;
        diag_error(e->file, e->line, e->col, "'?" "?' fallback must be %s, found %s", type_display(lr->elem), type_display(rt));
        return lr->elem;
    }
    if (strcmp(op, "&&") == 0 || strcmp(op, "||") == 0) {
        if (!type_unify(lt, type_prim(T_BOOL))) diag_error(e->a->file, e->a->line, e->a->col, "'%s' requires a bool operand, found %s", op, type_display(lt));
        if (!type_unify(rt, type_prim(T_BOOL))) diag_error(e->b->file, e->b->line, e->b->col, "'%s' requires a bool operand, found %s", op, type_display(rt));
        return type_prim(T_BOOL);
    }
    if (strcmp(op, "==") == 0 || strcmp(op, "!=") == 0) {
        Type *lr = type_resolve(lt), *rr = type_resolve(rt);
        bool lnull = lr->tag == T_NULL, rnull = rr->tag == T_NULL;
        if ((lnull && type_is_pointerish(rr)) || (rnull && type_is_pointerish(lr))) return type_prim(T_BOOL);
        if (type_unify(lt, rt) || type_unify(rt, lt)) return type_prim(T_BOOL);
        if (!type_unify(lt, rt)) diag_error(e->file, e->line, e->col, "cannot compare %s with %s", type_display(lt), type_display(rt));
        return type_prim(T_BOOL);
    }
    if (strcmp(op, "<") == 0 || strcmp(op, ">") == 0 || strcmp(op, "<=") == 0 || strcmp(op, ">=") == 0) {
        if (!type_unify(lt, rt)) { diag_error(e->file, e->line, e->col, "cannot compare %s with %s", type_display(lt), type_display(rt)); return type_prim(T_BOOL); }
        Type *r = type_force_default(lt);
        if (!type_is_numeric(r)) diag_error(e->file, e->line, e->col, "'%s' requires numeric operands, found %s", op, type_display(r));
        return type_prim(T_BOOL);
    }
    if (strcmp(op, "+") == 0) {
        Type *lr = type_resolve(lt), *rr = type_resolve(rt);
        if (lr->tag == T_STRING || rr->tag == T_STRING) {
            if (!type_unify(lt, type_prim(T_STRING)) || !type_unify(rt, type_prim(T_STRING)))
                diag_error(e->file, e->line, e->col, "'+' between %s and %s is not supported", type_display(lt), type_display(rt));
            return type_prim(T_STRING);
        }
        if (!type_unify(lt, rt)) { diag_error(e->file, e->line, e->col, "type mismatch in '+': %s vs %s", type_display(lt), type_display(rt)); return type_prim(T_UNKNOWN); }
        Type *r = type_force_default(lt);
        if (!type_is_numeric(r)) diag_error(e->file, e->line, e->col, "'+' requires numeric or string operands, found %s", type_display(r));
        return r;
    }
    /* - * / % */
    if (!type_unify(lt, rt)) { diag_error(e->file, e->line, e->col, "type mismatch in '%s': %s vs %s", op, type_display(lt), type_display(rt)); return type_prim(T_UNKNOWN); }
    Type *r = type_force_default(lt);
    if (!type_is_numeric(r)) diag_error(e->file, e->line, e->col, "'%s' requires numeric operands, found %s", op, type_display(r));
    return r;
}

static Type *check_unary(Mod *m, Node *e, Scope *sc, CheckCtx *ctx) {
    const char *op = e->str;
    if (strcmp(op, "&") == 0) {
        Type *inner = check_expr(m, e->a, sc, ctx);
        return type_pointer(inner);
    }
    Type *t = check_expr(m, e->a, sc, ctx);
    if (strcmp(op, "-") == 0) {
        Type *r = type_force_default(t);
        if (!type_is_numeric(r)) diag_error(e->file, e->line, e->col, "unary '-' requires a numeric operand, found %s", type_display(r));
        return t;
    }
    if (strcmp(op, "unwrap") == 0) {
        Type *r = type_resolve(t);
        if (r->tag != T_NULLABLE) {
            diag_error(e->file, e->line, e->col, "'!' can only unwrap a nullable (?T) value, found %s", type_display(r));
            return t;
        }
        return r->elem;
    }
    if (strcmp(op, "!") == 0) {
        if (!type_unify(t, type_prim(T_BOOL))) diag_error(e->file, e->line, e->col, "unary '!' requires a bool operand, found %s", type_display(t));
        return type_prim(T_BOOL);
    }
    if (strcmp(op, "*") == 0) {
        Type *r = type_resolve(t);
        if (r->tag != T_POINTER) { diag_error(e->file, e->line, e->col, "cannot dereference non-pointer type %s%s", type_display(r), null_hint(r)); return type_prim(T_UNKNOWN); }
        return r->elem;
    }
    return type_prim(T_UNKNOWN);
}

static Type *check_expr(Mod *m, Node *e, Scope *sc, CheckCtx *ctx) {
    Type *result;
    Type *expected = ctx->expect_type;   /* only the immediate expression sees it */
    ctx->expect_type = NULL;
    switch (e->kind) {
        case ND_INT_LIT: result = type_fresh_var(); break;
        case ND_FLOAT_LIT: result = type_fresh_var_default(type_prim(T_FLOAT)); break;
        case ND_STRING_LIT: result = type_prim(T_STRING); break;
        case ND_CHAR_LIT: result = type_prim(T_CHAR); break;
        case ND_BOOL_LIT: result = type_prim(T_BOOL); break;
        case ND_NULL_LIT: result = type_prim(T_NULL); break;

        case ND_IDENT: {
            Symbol *sym = scope_lookup(sc, e->str);
            if (sym) {
                if (sym->kind == SYM_VAR) {
                    e->sema_ref = sym; result = sym->type;
                    if (strcmp(sym->name, e->str) != 0) e->str = xstrdup(sym->name); /* module-level name -> qualified */
                    break;
                }
                if (sym->kind == SYM_MODULE) { e->sema_ref = sym; result = type_prim(T_VOID); break; }
                if (sym->kind == SYM_ENUM) { e->sema_ref = sym; result = type_prim(T_VOID); break; }
                diag_error(e->file, e->line, e->col, "'%s' is not a value", e->str);
                result = type_prim(T_UNKNOWN);
                break;
            }
            if (ctx->current_struct) {
                Type *ft = NULL;
                if (struct_has_field(ctx->current_struct, e->str, &ft)) {
                    e->bval = true; /* implicit self.field access */
                    result = ft;
                    break;
                }
            }
            diag_error(e->file, e->line, e->col, "undefined identifier '%s'", e->str);
            result = type_prim(T_UNKNOWN);
            break;
        }

        case ND_ARRAY_LIT: {
            Type *exp_arr = expected ? type_resolve(expected) : NULL;
            Type *exp_elem = (exp_arr && exp_arr->tag == T_ARRAY) ? exp_arr->elem : NULL;
            if (e->list.len == 0) { result = exp_elem ? type_array(exp_elem) : type_array(type_fresh_var()); break; }
            if (exp_elem) {
                /* the declared element type (e.g. an interface) wins over the first element's */
                for (size_t i = 0; i < e->list.len; i++) {
                    Node *it = e->list.items[i];
                    ctx->expect_type = exp_elem;
                    Type *it_t = check_expr(m, it, sc, ctx);
                    if (!type_unify(exp_elem, it_t)) diag_error(it->file, it->line, it->col, "array element type mismatch: expected %s, found %s", type_display(exp_elem), type_display(it_t));
                }
                result = type_array(exp_elem);
                break;
            }
            Type *elem = check_expr(m, e->list.items[0], sc, ctx);
            for (size_t i = 1; i < e->list.len; i++) {
                Node *it = e->list.items[i];
                Type *it_t = check_expr(m, it, sc, ctx);
                if (!type_unify(elem, it_t)) diag_error(it->file, it->line, it->col, "array element type mismatch: expected %s, found %s", type_display(elem), type_display(it_t));
            }
            result = type_array(elem);
            break;
        }

        case ND_BINARY: result = check_binary(m, e, sc, ctx); break;
        case ND_UNARY: result = check_unary(m, e, sc, ctx); break;
        case ND_SPAWN: {
            Node *call = e->a;
            result = type_prim(T_INT); /* the thread id, for sync::join */
            bool have_sync = false;
            for (size_t i = 0; i < m->cur->symbols.len; i++) {
                Symbol *g = m->cur->symbols.items[i];
                if (g->kind == SYM_MODULE && g->std_module_name && strcmp(g->std_module_name, "sync") == 0) have_sync = true;
            }
            if (!have_sync) diag_error(e->file, e->line, e->col, "spawn needs the sync module: const sync = @import(\"std/sync\")");
            if (call->kind != ND_CALL || call->a->kind != ND_IDENT) {
                diag_error(e->file, e->line, e->col, "spawn must be followed by a call to a function, e.g. spawn worker(c)");
                check_expr(m, call, sc, ctx);
                break;
            }
            check_expr(m, call, sc, ctx);
            Symbol *fs = (Symbol *)call->sema_ref;
            if (call->bval || !fs || fs->kind != SYM_FN || fs->is_method) {
                diag_error(e->file, e->line, e->col, "spawn can only start a plain function (not a method or a struct constructor)");
                break;
            }
            if (!e->bval) { e->bval = true; pv_push(&m->out->spawns, e); }
            break;
        }
        case ND_CALL: ctx->call_expect = expected; result = check_call(m, e, sc, ctx); break;

        case ND_INDEX: {
            Type *base_t = type_resolve(check_expr(m, e->a, sc, ctx));
            Type *idx_t = type_force_default(check_expr(m, e->b, sc, ctx));
            if (!type_is_integer(idx_t)) diag_error(e->b->file, e->b->line, e->b->col, "array index must be an integer, found %s", type_display(idx_t));
            if (base_t->tag == T_ARRAY) { result = base_t->elem; break; }
            if (base_t->tag == T_STRING) { result = type_prim(T_CHAR); break; }
            diag_error(e->file, e->line, e->col, "cannot index into type %s%s", type_display(base_t), null_hint(base_t));
            result = type_prim(T_UNKNOWN);
            break;
        }

        case ND_FIELD_ACCESS: {
            Type *base_t = type_resolve(check_expr(m, e->a, sc, ctx));
            StructInfo *si = struct_info_for_type(m, base_t);
            if (!si) { diag_error(e->file, e->line, e->col, "cannot access field '%s' on non-struct type %s%s", e->str, type_display(base_t), null_hint(base_t)); result = type_prim(T_UNKNOWN); break; }
            Type *ft = NULL;
            if (struct_has_field(si, e->str, &ft)) { result = ft; break; }
            diag_error(e->file, e->line, e->col, "struct '%s' has no field '%s'", si->name, e->str);
            result = type_prim(T_UNKNOWN);
            break;
        }

        case ND_NS_ACCESS: {
            Node *base = e->a;
            Type *base_t = check_expr(m, base, sc, ctx);
            Symbol *base_sym = (Symbol *)base->sema_ref;
            if (base_sym && base_sym->kind == SYM_ENUM) {
                for (size_t i = 0; i < base_sym->enum_variants.len; i++) {
                    if (strcmp((char *)base_sym->enum_variants.items[i], e->str) == 0) { result = type_enum_named(base_sym->name); goto done; }
                }
                diag_error(e->file, e->line, e->col, "enum '%s' has no variant '%s'", base_sym->name, e->str);
                result = type_prim(T_UNKNOWN);
                break;
            }
            if (base_sym && base_sym->kind == SYM_MODULE && base_sym->module_scope && !base_sym->std_module_name && !base_sym->is_c_module) {
                Symbol *member = scope_lookup_local(base_sym->module_scope, e->str);
                if (member && member->kind == SYM_ENUM) {
                    /* geometry::Color (as the base of geometry::Color::Red): same as a bare enum name */
                    e->sema_ref = member;
                    result = type_prim(T_VOID);
                    break;
                }
                if (member && member->kind == SYM_VAR) {
                    /* geometry::origin: a global of another module -> plain identifier of its qualified name */
                    e->kind = ND_IDENT;
                    e->str = xstrdup(member->name);
                    e->a = NULL;
                    e->sema_ref = member;
                    result = member->type;
                    break;
                }
                diag_error(e->file, e->line, e->col, "no value '%s' in module '%s'", e->str, base_sym->name);
                result = type_prim(T_UNKNOWN);
                break;
            }
            diag_error(e->file, e->line, e->col, "'::%s' is only supported as part of a call or enum variant reference", e->str);
            (void)base_t;
            result = type_prim(T_UNKNOWN);
            break;
        }

        case ND_IMPORT: case ND_CIMPORT:
            diag_error(e->file, e->line, e->col, "@import/@c can only appear as the initializer of a top-level const/let");
            result = type_prim(T_UNKNOWN);
            break;

        default:
            diag_error(e->file, e->line, e->col, "internal error: unhandled expression kind %d", e->kind);
            result = type_prim(T_UNKNOWN);
            break;
    }
done:
    e->sema_type = result;
    return result;
}

/* ==================== statement checking ==================== */

static bool is_assignable(Node *e) {
    if (e->kind == ND_IDENT || e->kind == ND_FIELD_ACCESS || e->kind == ND_INDEX) return true;
    if (e->kind == ND_UNARY && strcmp(e->str, "*") == 0) return true;
    return false;
}

static void check_stmt(Mod *m, Node *s, Scope *sc, CheckCtx *ctx) {
    switch (s->kind) {
        case ND_LET: {
            Type *declared = s->type_ann ? type_expr_to_type(m, s->type_ann, NULL) : NULL;
            ctx->expect_type = declared;
            Type *init_t = check_expr(m, s->a, sc, ctx);
            Type *final_t;
            if (s->type_ann) {
                final_t = declared;
                if (!type_unify(final_t, init_t)) diag_error(s->file, s->line, s->col, "cannot initialize '%s' of type %s with value of type %s", s->str, type_display(final_t), type_display(init_t));
            } else {
                final_t = init_t;
            }
            Symbol *var = sym_new(SYM_VAR, s->str);
            var->type = final_t;
            var->is_const = s->bval;
            scope_define(sc, var);
            s->sema_type = final_t;
            s->sema_ref = var;
            break;
        }
        case ND_ASSIGN: {
            if (!is_assignable(s->a)) { diag_error(s->a->file, s->a->line, s->a->col, "left-hand side of assignment is not assignable"); check_expr(m, s->a, sc, ctx); check_expr(m, s->b, sc, ctx); break; }
            Type *lt = check_expr(m, s->a, sc, ctx);
            if (s->a->kind == ND_IDENT) {
                Symbol *sym = (Symbol *)s->a->sema_ref;
                if (sym && sym->kind == SYM_VAR && sym->is_const) diag_error(s->file, s->line, s->col, "cannot assign to const '%s'", sym->name);
            }
            Type *rt = check_expr(m, s->b, sc, ctx);
            if (strcmp(s->str, "=") == 0) {
                if (!type_unify(lt, rt)) diag_error(s->file, s->line, s->col, "cannot assign %s to %s", type_display(rt), type_display(lt));
            } else {
                Type *ltr = type_resolve(lt);
                if (ltr->tag == T_STRING && strcmp(s->str, "+=") == 0) {
                    if (!type_unify(rt, type_prim(T_STRING))) diag_error(s->file, s->line, s->col, "'+=' on a string requires a string, found %s", type_display(rt));
                } else {
                    if (!type_unify(lt, rt)) diag_error(s->file, s->line, s->col, "type mismatch in '%s': %s vs %s", s->str, type_display(lt), type_display(rt));
                    Type *ltr2 = type_force_default(lt);
                    if (!type_is_numeric(ltr2)) diag_error(s->file, s->line, s->col, "'%s' requires numeric operands, found %s", s->str, type_display(ltr2));
                }
            }
            break;
        }
        case ND_EXPR_STMT:
            check_expr(m, s->a, sc, ctx);
            break;
        case ND_IF: {
            Type *ct = check_expr(m, s->a, sc, ctx);
            if (!type_unify(ct, type_prim(T_BOOL))) diag_error(s->a->file, s->a->line, s->a->col, "if-condition must be bool, found %s", type_display(ct));
            bool neq = false;
            Symbol *nv = null_test(sc, s->a, &neq);
            check_block_narrowed(m, s->b, sc, ctx, (nv && neq) ? nv : NULL);
            if (s->c) {
                if (s->c->kind == ND_IF) check_stmt(m, s->c, sc, ctx);
                else check_block_narrowed(m, s->c, sc, ctx, (nv && !neq) ? nv : NULL);
            }
            break;
        }
        case ND_FOR_COND: {
            Type *ct = check_expr(m, s->a, sc, ctx);
            if (!type_unify(ct, type_prim(T_BOOL))) diag_error(s->a->file, s->a->line, s->a->col, "for-condition must be bool, found %s", type_display(ct));
            ctx->loop_depth++;
            check_block(m, s->b, sc, ctx);
            ctx->loop_depth--;
            break;
        }
        case ND_FOR_IN: {
            Type *it_t = type_resolve(check_expr(m, s->a, sc, ctx));
            Type *elem_t;
            if (it_t->tag == T_ARRAY) elem_t = it_t->elem;
            else if (it_t->tag == T_STRING) elem_t = type_prim(T_CHAR);
            else { diag_error(s->a->file, s->a->line, s->a->col, "for-in requires an array or string, found %s", type_display(it_t)); elem_t = type_prim(T_UNKNOWN); }
            Scope *body_sc = scope_new(sc);
            Symbol *var = sym_new(SYM_VAR, s->str);
            var->type = elem_t;
            scope_define(body_sc, var);
            ctx->loop_depth++;
            for (size_t i = 0; i < s->b->list.len; i++) check_stmt(m, s->b->list.items[i], body_sc, ctx);
            ctx->loop_depth--;
            break;
        }
        case ND_BREAK: case ND_CONTINUE:
            if (ctx->loop_depth == 0)
                diag_error(s->file, s->line, s->col, "'%s' outside of a for loop", s->kind == ND_BREAK ? "break" : "continue");
            break;
        case ND_RETURN: {
            if (s->a) {
                if (call_is_error_ctor(s->a)) {
                    check_expr(m, s->a, sc, ctx);
                    if (!type_unify(ctx->fn_ret_type, type_prim(T_ERROR_T)) && type_resolve(ctx->fn_ret_type)->tag != T_ERROR_T) {
                        /* only functions with error-inclusive inferred return type reach here; nothing further to check */
                    }
                } else {
                    ctx->expect_type = ctx->fn_ret_type;
                    Type *rt = check_expr(m, s->a, sc, ctx);
                    if (!type_unify(ctx->fn_ret_type, rt)) diag_error(s->file, s->line, s->col, "return type mismatch: function returns %s, found %s", type_display(ctx->fn_ret_type), type_display(rt));
                }
            } else {
                if (!type_unify(ctx->fn_ret_type, type_prim(T_VOID)) && type_resolve(ctx->fn_ret_type)->tag != T_ERROR_T) {
                    diag_error(s->file, s->line, s->col, "bare return in a function that returns %s", type_display(ctx->fn_ret_type));
                }
            }
            break;
        }
        default:
            diag_error(s->file, s->line, s->col, "internal error: unhandled statement kind %d", s->kind);
            break;
    }
}

static void check_block_narrowed(Mod *m, Node *block, Scope *parent, CheckCtx *ctx, Symbol *narrow) {
    Scope *inner = scope_new(parent);
    if (narrow) scope_define(inner, narrowed_copy(narrow));
    for (size_t i = 0; i < block->list.len; i++) {
        Node *st = block->list.items[i];
        check_stmt(m, st, inner, ctx);
        /* guard: `if x == null { return }` makes x non-null for the rest of this block */
        if (st->kind == ND_IF && !st->c && block_terminates(st->b)) {
            bool neq = false;
            Symbol *v = null_test(inner, st->a, &neq);
            if (v && !neq) {
                if (scope_lookup_local(inner, v->name) == v) v->type = type_resolve(v->type)->elem;
                else scope_define(inner, narrowed_copy(v));
            }
        }
    }
}
static void check_block(Mod *m, Node *block, Scope *parent, CheckCtx *ctx) {
    check_block_narrowed(m, block, parent, ctx, NULL);
}

/* ==================== top level ==================== */

static void check_fn_body(Mod *m, Symbol *fn) {
    if (!fn->fn_node->a) return; /* signature only (interface/trait) */
    m->cur = mod_scope(m, fn->fn_node ? fn->fn_node->mod : NULL);
    Scope *fn_scope = scope_new(m->cur);
    for (size_t i = 0; i < fn->param_names.len; i++) {
        Symbol *p = sym_new(SYM_VAR, fn->param_names.items[i]);
        p->type = fn->param_types.items[i];
        scope_define(fn_scope, p);
    }
    CheckCtx ctx;
    ctx.fn_ret_type = fn->ret_type;
    ctx.loop_depth = 0; ctx.expect_type = NULL; ctx.call_expect = NULL;
    ctx.current_struct = NULL;
    if (fn->is_method && fn->owner_struct) {
        Symbol *owner = scope_lookup(m->global, fn->owner_struct);
        if (owner && owner->kind == SYM_STRUCT) ctx.current_struct = owner->struct_info;
    }
    check_block_narrowed(m, fn->fn_node->a, fn_scope, &ctx, NULL); /* also applies `if x == null { return }` guards */
}

static bool dir_exists(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

/* "std/io" -> "std.io" (the internal registry name); anything else -> NULL */
static char *std_import_dotted(const char *spec) {
    if (strncmp(spec, "std/", 4) != 0) return NULL;
    if (strchr(spec + 4, '/') || !spec[4]) return NULL;
    char *d = xstrdup(spec);
    d[3] = '.';
    return d;
}

static void handle_top_level_import(Mod *m, Node *let_node) {
    Node *imp = let_node->a;
    Symbol *mod;
    if (imp->kind == ND_IMPORT) {
        char *std_dotted = std_import_dotted(imp->str);
        if (strcmp(imp->str, "std") == 0) {
            diag_error(imp->file, imp->line, imp->col, "@import(\"std\") (bulk import) has been removed; import individual modules like @import(\"std/io\") instead");
            mod = sym_new(SYM_MODULE, let_node->str);
            mod->module_scope = scope_new(NULL);
        } else if (std_dotted) {
            mod = builtins_lookup_std_module(std_dotted);
            if (!mod) {
                diag_error(imp->file, imp->line, imp->col, "unknown standard library module '%s'", imp->str);
                mod = sym_new(SYM_MODULE, let_node->str);
                mod->module_scope = scope_new(NULL);
            } else {
                /* inside a project the module is the one in expansion/std/<module>/ */
                char project_dir[300];
                snprintf(project_dir, sizeof(project_dir), "expansion/std/%s", std_dotted + 4);
                if (dir_exists("expansion") && !dir_exists(project_dir))
                    diag_error(imp->file, imp->line, imp->col, "module '%s' is missing from this project (expansion/std/%s); run `x std install` to restore it", imp->str, std_dotted + 4);
                bool already = false;
                for (size_t i = 0; i < m->out->used_std_modules.len; i++)
                    if (strcmp((char *)m->out->used_std_modules.items[i], mod->std_module_name) == 0) already = true;
                if (!already) pv_push(&m->out->used_std_modules, xstrdup(mod->std_module_name));
            }
        } else {
            /* a module of this project: src/<path>.x, src/<path>/ or the same under
             * expansion/ (the loader found and parsed it; "expansion" is not part
             * of the name). Its names live in its own scope. */
            size_t sl = strlen(imp->str);
            if (strncmp(imp->str, "std/", 4) == 0)
                diag_error(imp->file, imp->line, imp->col, "module '%s' not found: standard modules are std/<name>, e.g. std/io", imp->str);
            else if (strncmp(imp->str, "std.", 4) == 0)
                diag_error(imp->file, imp->line, imp->col, "'%s' is no longer supported: write @import(\"std/%s\")", imp->str, imp->str + 4);
            else if (sl > 2 && imp->str[sl - 2] == '.' && imp->str[sl - 1] == 'x')
                diag_error(imp->file, imp->line, imp->col, "module paths have no extension: write @import(\"%.*s\")", (int)(sl - 2), imp->str);
            mod = sym_new(SYM_MODULE, let_node->str);
            mod->module_scope = mod_scope(m, imp->str);
        }
        free(std_dotted);
    } else { /* ND_CIMPORT */
        mod = sym_new(SYM_MODULE, let_node->str);
        mod->module_scope = scope_new(NULL);
        mod->is_c_module = true;
        mod->c_header = xstrdup(imp->str);
        bool already = false;
        for (size_t i = 0; i < m->out->c_headers.len; i++)
            if (strcmp((char *)m->out->c_headers.items[i], imp->str) == 0) already = true;
        if (!already) pv_push(&m->out->c_headers, xstrdup(imp->str));
    }
    mod->name = xstrdup(let_node->str);
    scope_define(m->cur, mod);   /* imports are per module: the alias is private to the importing module */
    let_node->sema_ref = mod;
}

SemaResult sema_analyze(Node *program) {
    SemaResult out;
    pv_init(&out.structs);
    pv_init(&out.interfaces);
    pv_init(&out.spawns);
    pv_init(&out.functions);
    pv_init(&out.enums);
    pv_init(&out.globals);
    pv_init(&out.global_inits);
    pv_init(&out.c_headers);
    pv_init(&out.used_std_modules);
    out.global_scope = scope_new(NULL);
    out.ok = true;

    Mod m; m.out = &out; m.global = out.global_scope; m.cur = m.global;
    pv_init(&m.mod_names); pv_init(&m.mod_scopes);
    g_conform_mod = &m;
    type_conforms_hook = sema_conforms;

    /* pass 0: declarations of non-entry modules get unique qualified names
     * (geometry/shapes + Point -> geometry__shapes__Point); inside their own
     * module they are still found by the plain name (see register_plain) */
    for (size_t i = 0; i < program->list.len; i++) {
        Node *item = program->list.items[i];
        if (!item->mod || !*item->mod) continue;
        bool is_import = item->kind == ND_LET && item->a && (item->a->kind == ND_IMPORT || item->a->kind == ND_CIMPORT);
        bool renames = item->kind == ND_STRUCT_DECL || item->kind == ND_ENUM_DECL || item->kind == ND_INTERFACE_DECL ||
                       item->kind == ND_TRAIT_DECL || item->kind == ND_FN_DECL || (item->kind == ND_LET && !is_import);
        if (!renames || !item->str) continue;
        item->plain = item->str;
        item->str = qualify_name(item->mod, item->plain);
        if (item->kind == ND_STRUCT_DECL)
            for (size_t k = 0; k < item->list.len; k++) {
                Node *member = item->list.items[k];
                if (member->kind == ND_FN_DECL) member->str2 = xstrdup(item->str); /* methods belong to the qualified struct */
            }
    }

    /* pass 1a: imports (so functions can reference module aliases) */
    for (size_t i = 0; i < program->list.len; i++) {
        Node *item = program->list.items[i];
        if (item->kind == ND_LET && item->a && (item->a->kind == ND_IMPORT || item->a->kind == ND_CIMPORT)) {
            use_module_of(&m, item);
            handle_top_level_import(&m, item);
        }
    }

    /* pass 1b: struct/enum/interface/trait/fn shells */
    for (size_t i = 0; i < program->list.len; i++) {
        Node *item = program->list.items[i];
        use_module_of(&m, item);
        switch (item->kind) {
            case ND_STRUCT_DECL:
                if (is_generic_decl(item)) {
                    if (scope_lookup_local(m.global, item->str)) { diag_error(item->file, item->line, item->col, "'%s' is already declared", item->plain ? item->plain : item->str); break; }
                    Symbol *g = sym_new(SYM_STRUCT, item->str);
                    g->is_generic = true;
                    g->fn_node = item;
                    for (size_t q = 0; q < item->a->list.len; q++) pv_push(&g->generic_params, xstrdup(((Node *)item->a->list.items[q])->str));
                    scope_define(m.global, g);
                    register_plain(&m, item, g);
                } else {
                    declare_struct_shell(&m, item);
                    Symbol *ss = scope_lookup_local(m.global, item->str);
                    if (ss) register_plain(&m, item, ss);
                }
                break;
            case ND_ENUM_DECL: {
                Symbol *sym = sym_new(SYM_ENUM, item->str);
                for (size_t j = 0; j < item->list.len; j++) pv_push(&sym->enum_variants, xstrdup(((Node *)item->list.items[j])->str));
                scope_define(m.global, sym);
                register_plain(&m, item, sym);
                pv_push(&out.enums, sym);
                break;
            }
            case ND_INTERFACE_DECL: { Symbol *sym = sym_new(SYM_INTERFACE, item->str); scope_define(m.global, sym); register_plain(&m, item, sym); pv_push(&out.interfaces, sym); break; }
            case ND_TRAIT_DECL: { Symbol *sym = sym_new(SYM_TRAIT, item->str); scope_define(m.global, sym); register_plain(&m, item, sym); break; }
            case ND_FN_DECL: {
                if (scope_lookup_local(m.global, item->str)) { diag_error(item->file, item->line, item->col, "'%s' is already declared", item->plain ? item->plain : item->str); break; }
                if (item->list2.len > 0) {
                    /* generic: remember the declaration, instantiate on use */
                    Symbol *g = sym_new(SYM_FN, item->str);
                    g->is_generic = true;
                    g->fn_node = item;
                    for (size_t k = 0; k < item->list2.len; k++) pv_push(&g->generic_params, xstrdup(((Node *)item->list2.items[k])->str));
                    scope_define(m.global, g);
                    register_plain(&m, item, g);
                    break;
                }
                break; /* signature is declared in pass 1c, once every struct shell exists */
            }
            case ND_USE_DECL: {
                Symbol *target = scope_lookup(m.cur, item->str);
                if (!target) diag_error(item->file, item->line, item->col, "'use %s as %s': '%s' is not defined", item->str, item->str2, item->str);
                else scope_define_as(m.cur, item->str2, target); /* one more name for the same symbol */
                break;
            }
            default: break;
        }
    }

    /* pass 1c: plain function signatures (they may mention generic struct instances) */
    pv_init(&g_pending_conformance);
    g_pass2_done = false;
    for (size_t i = 0; i < program->list.len; i++) {
        Node *item = program->list.items[i];
        if (item->kind != ND_FN_DECL || item->list2.len > 0) continue;
        if (scope_lookup_local(m.global, item->str)) continue; /* duplicate already reported in pass 1b */
        use_module_of(&m, item);
        Symbol *fn = declare_fn_signature(&m, item, NULL);
        scope_define(m.global, fn);
        register_plain(&m, item, fn);
        pv_push(&out.functions, fn);
    }

    /* pass 2: fill struct fields/methods, interface/trait signatures */
    for (size_t i = 0; i < program->list.len; i++) {
        Node *item = program->list.items[i];
        use_module_of(&m, item);
        if (item->kind == ND_STRUCT_DECL && is_generic_decl(item)) continue;
        if (item->kind == ND_STRUCT_DECL) fill_struct_body(&m, item);
        else if (item->kind == ND_INTERFACE_DECL || item->kind == ND_TRAIT_DECL) fill_iface_or_trait(&m, item);
    }
    for (size_t i = 0; i < out.structs.len; i++) fixup_conformances(&m, out.structs.items[i]);
    for (size_t i = 0; i < program->list.len; i++) {
        Node *item = program->list.items[i];
        use_module_of(&m, item);
        if (item->kind == ND_STRUCT_DECL && !is_generic_decl(item)) check_conformance(&m, item);
    }
    g_pass2_done = true;
    for (size_t i = 0; i < g_pending_conformance.len; i++) {
        use_module_of(&m, g_pending_conformance.items[i]);
        check_conformance(&m, g_pending_conformance.items[i]);
    }

    /* pass 3a: top-level let/const (non-import initializers). These come before
     * the function bodies so that functions can use the globals. */
    CheckCtx top_ctx; top_ctx.fn_ret_type = type_prim(T_VOID); top_ctx.current_struct = NULL; top_ctx.loop_depth = 0; top_ctx.expect_type = NULL; top_ctx.call_expect = NULL;
    for (size_t i = 0; i < program->list.len; i++) {
        Node *item = program->list.items[i];
        if (item->kind == ND_LET && !(item->a && (item->a->kind == ND_IMPORT || item->a->kind == ND_CIMPORT))) {
            use_module_of(&m, item);
            Type *init_t = check_expr(&m, item->a, m.cur, &top_ctx);
            Type *final_t = item->type_ann ? type_expr_to_type(&m, item->type_ann, NULL) : init_t;
            if (item->type_ann && !type_unify(final_t, init_t)) diag_error(item->file, item->line, item->col, "cannot initialize '%s' of type %s with value of type %s", item->plain ? item->plain : item->str, type_display(final_t), type_display(init_t));
            Symbol *var = sym_new(SYM_VAR, item->str);
            var->type = final_t;
            var->is_const = item->bval;
            scope_define(m.global, var);
            register_plain(&m, item, var);
            item->sema_type = final_t;
            item->sema_ref = var;
            pv_push(&out.globals, var);
            pv_push(&out.global_inits, item);
        }
    }

    /* pass 3b: check all function/method bodies (instances created on the way are appended) */
    for (size_t i = 0; i < out.functions.len; i++) check_fn_body(&m, out.functions.items[i]);

    /* pass 4: finalize inference */
    type_default_all_unbound();

    out.ok = !diag_has_errors();
    g_conform_mod = NULL;
    return out;
}
