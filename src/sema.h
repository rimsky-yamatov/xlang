/* sema.h - name resolution + type inference/checking.
 *
 * Walks the AST produced by parser.c, resolves every identifier, infers
 * and checks every type, and fills in Node::sema_type / Node::sema_ref
 * along the way. Produces a SemaResult that codegen.c consumes directly
 * (resolved struct/function/enum/global lists; no need to re-walk the
 * raw AST for declarations).
 */
#ifndef X_SEMA_H
#define X_SEMA_H

#include "ast.h"
#include "type.h"
#include <stdbool.h>

typedef enum { SYM_VAR, SYM_FN, SYM_STRUCT, SYM_INTERFACE, SYM_TRAIT, SYM_ENUM, SYM_MODULE, SYM_SELF_FIELD } SymKind;

typedef struct StructInfo {
    char *name;
    PtrVec field_names;   /* char* */
    PtrVec field_types;   /* Type* */
    PtrVec methods;       /* Symbol* (SYM_FN, is_method=true) */
    PtrVec conformances;  /* char* interface/trait names */
    Node *decl_node;
    struct Symbol *generic_of;   /* template this struct was instantiated from (or NULL) */
    struct Type **targs;         /* the type arguments of that instantiation */
    size_t ntargs;
} StructInfo;

typedef struct Scope Scope;

typedef struct Symbol {
    SymKind kind;
    char *name;
    Type *type;           /* SYM_VAR: variable type. SYM_FN: unused (see below). */
    bool is_const;

    /* SYM_FN */
    PtrVec param_names;   /* char* */
    PtrVec param_types;   /* Type* */
    Type *ret_type;
    bool is_method;
    char *owner_struct;
    Node *fn_node;
    bool has_error_return; /* body contains `return error(...)` => Result-wrapped return */
    bool is_builtin;        /* true for std-library / @c signatures: codegen must not emit a body */
    char *builtin_c_name;   /* the raw C symbol name to call for builtins */

    /* SYM_STRUCT */
    StructInfo *struct_info;

    /* SYM_ENUM */
    PtrVec enum_variants; /* char* */

    /* SYM_INTERFACE / SYM_TRAIT */
    PtrVec method_sigs;   /* Symbol* SYM_FN signatures */
    bool is_generic;      /* fn name<T>(...): never emitted itself, only its instances */
    PtrVec generic_params;  /* char* type parameter names */
    PtrVec instance_keys;   /* char* mangled instance names, parallel to instances */
    PtrVec instances;       /* Symbol* already created instances */

    /* SYM_MODULE */
    Scope *module_scope;
    bool is_c_module;
    char *c_header;
    char *std_module_name; /* e.g. "io", "array" ... for std.* modules */
} Symbol;

struct Scope {
    Scope *parent;
    PtrVec symbols; /* Symbol* */
    PtrVec keys;    /* char*: the name each symbol is looked up by (usually sym->name) */
};

Scope *scope_new(Scope *parent);
void scope_define_as(Scope *s, const char *key, Symbol *sym); /* visible as `key` */
Symbol *scope_lookup(Scope *s, const char *name);
Symbol *scope_lookup_local(Scope *s, const char *name);
void scope_define(Scope *s, Symbol *sym);

typedef struct {
    PtrVec structs;        /* StructInfo* */
    PtrVec spawns;         /* Node* ND_SPAWN, each gets a generated thread trampoline */
    PtrVec interfaces;     /* Symbol* SYM_INTERFACE, in declaration order (index = vtable id) */
    PtrVec functions;      /* Symbol* SYM_FN with bodies (free functions + methods) */
    PtrVec enums;          /* Symbol* SYM_ENUM */
    PtrVec globals;        /* Symbol* SYM_VAR, real top-level let/const (not module bindings) */
    PtrVec global_inits;   /* Node* matching globals, the ND_LET node (for its init expr)      */
    PtrVec c_headers;      /* char*, deduplicated @c(...) header names */
    PtrVec used_std_modules; /* char*, deduplicated e.g. "io","array" */
    Scope *global_scope;
    bool ok;
} SemaResult;

/* Analyzes a single, already-merged program (multi-file programs should be
 * spliced into one ND_PROGRAM's item list by the loader before calling
 * this - see loader.h). Returns ok=false if any error was recorded (check
 * diag_has_errors() for details after calling). */
SemaResult sema_analyze(Node *program);

#endif /* X_SEMA_H */
