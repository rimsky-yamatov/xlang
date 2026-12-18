/* type.h - the X type system: primitives, pointers, arrays, maps, structs,
 * enums, and unification variables used during type inference. */
#ifndef X_TYPE_H
#define X_TYPE_H

#include "util.h"
#include <stdbool.h>

typedef enum {
    T_INT, T_UINT, T_FLOAT, T_BOOL, T_CHAR, T_STRING,
    T_INT8, T_INT16, T_INT32, T_INT64,
    T_UINT8, T_UINT16, T_UINT32, T_UINT64,
    T_FLOAT32, T_FLOAT64,
    T_VOID,
    T_POINTER,
    T_ARRAY,
    T_MAP,
    T_STRUCT,
    T_INTERFACE, /* a value of any struct that declares conformance (vtable dispatch) */
    T_NULLABLE,  /* ?T: T or null (T is a struct, interface, pointer, array or map) */
    T_CHAN,      /* chan<T>: a thread-safe FIFO channel */
    T_ENUM,
    T_ERROR_T,   /* the builtin `error` type */
    T_NULL,      /* type of the `null` literal; unifies with pointer/struct */
    T_SELF,      /* abstract `Self` placeholder inside a bare interface/trait signature */
    T_VAR,       /* unification variable, resolved via var_bound */
    T_UNKNOWN    /* error-recovery sentinel; never a real diagnostic-worthy mismatch */
} TypeTag;

typedef struct Type Type;
struct Type {
    TypeTag tag;
    Type *elem;                    /* pointer/array inner type, or map value type */
    Type *key;                     /* map key type */
    char *name;                    /* struct/enum name */
    struct StructInfo *struct_info;/* resolved, for T_STRUCT */
    struct EnumInfo *enum_info;    /* resolved, for T_ENUM */
    int var_id;
    Type *var_bound;
};

void type_system_init(void);

Type *type_prim(TypeTag tag);      /* singleton for non-parametric tags */
Type *type_pointer(Type *inner);
Type *type_array(Type *elem);
Type *type_map(Type *key, Type *val);
Type *type_struct_named(const char *name);
Type *type_enum_named(const char *name);
Type *type_interface_named(const char *name);
Type *type_nullable(Type *elem);
Type *type_chan(Type *elem);
/* Set by sema: does struct `s` declare conformance to interface `i`? */
extern bool (*type_conforms_hook)(const char *struct_name, const char *iface_name);
Type *type_fresh_var(void);                       /* defaults to `int` if never constrained   */
Type *type_fresh_var_default(Type *fallback);      /* defaults to `fallback` if never constrained */
void type_default_all_unbound(void);               /* call once after inference to apply defaults */

Type *type_resolve(Type *t);
Type *type_force_default(Type *t); /* like type_resolve, but if still a free
    var, immediately commits it to ITS OWN registered fallback (not a
    hardcoded one) instead of leaving it for the end-of-program pass -
    needed by any check that must see a concrete tag *before* inference
    of the rest of the program has finished. */       /* follow var_bound chain to the current type */
bool type_unify(Type *a, Type *b); /* attempt unification; true on success */
bool type_equal(Type *a, Type *b); /* structural equality after resolving */

bool type_is_numeric(Type *t);
bool type_is_integer(Type *t);
bool type_is_float(Type *t);
bool type_is_pointerish(Type *t);  /* pointer, struct (ref semantics), or array/map (ref semantics) */

const char *type_display(Type *t); /* human readable, for diagnostics; returns a static-ish buffer */

/* Looks up a builtin primitive type by its X source name ("int", "string",
 * "float32", ...). Returns NULL if `name` isn't a builtin primitive
 * (caller should then check user-defined struct/enum names). */
Type *type_lookup_primitive_name(const char *name);

#endif /* X_TYPE_H */
