/* xruntime.h - core value representations used by every compiled X
 * program: strings, dynamic arrays, string-keyed maps, and the `error`
 * type. Every std_*.h module builds on these.
 *
 * Design notes (documented here because they shape every std module):
 *  - x_string is a fat pointer {data,len}; `data` is additionally
 *    NUL-terminated as a convenience for @c interop, but `len` (not the
 *    NUL) is the authoritative length so embedded NULs are safe.
 *  - x_array / x_map store every element/value in a uniform 8-byte
 *    x_cell (int64_t, double, or void*). Narrower X integer types
 *    (int8, uint16, ...) are still checked precisely by the X type
 *    checker; only the *runtime container slot* is widened uniformly,
 *    which keeps the array/map runtime tiny. Strings placed into a
 *    container are heap-boxed (xstd_box_string); everything else that
 *    takes the pointer slot (structs, raw pointers, nested
 *    arrays/maps) is already a pointer and is stored directly.
 *  - X struct values are always represented as C pointers (X_Foo*),
 *    which is what lets `let u: User = null` work uniformly.
 */
#ifndef X_RUNTIME_H
#define X_RUNTIME_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

typedef struct {
    char *data;
    int64_t len;
} x_string;

typedef struct {
    bool has_error;
    x_string message;
} x_error;

typedef union {
    int64_t i;
    double f;
    void *p;
} x_cell;

typedef struct {
    x_cell *data;
    int64_t len;
    int64_t cap;
} x_array;

typedef struct x_map_entry {
    char *key;
    x_cell value;
    struct x_map_entry *next;
} x_map_entry;

typedef struct {
    x_map_entry **buckets;
    int64_t bucket_count;
    int64_t count;
} x_map;

/* aborts the process with a message on allocation failure, same
 * fail-loudly philosophy as the compiler itself. */
void *xrt_alloc(size_t n);

/* channel handle (std.sync) */
typedef struct x_chan x_chan;
/* x! on a null value */
void xrt_null_panic(const char *file, int line);

/* Interface dispatch. Every struct instance starts with a pointer to its
 * x_typeinfo; an interface-typed value is just that struct pointer. The
 * typeinfo maps each interface the struct conforms to onto a vtable of
 * method pointers (in the interface's declaration order). */
typedef struct { int id; void *const *vt; } x_ifacemap;
typedef struct { const char *name; const x_ifacemap *ifaces; } x_typeinfo;
void *const *x_vt_lookup(const void *obj, int iface_id);
void *xrt_realloc(void *p, size_t n);

void xrt_set_args(int argc, char **argv);
int xrt_argc(void);
char **xrt_argv(void);

/* string helpers used throughout codegen and the stdlib */
x_string xstr_from_cstr(const char *s);      /* copies */
x_string xstr_from_bytes(const char *s, int64_t len); /* copies */
char *xstr_to_cstr(x_string s);               /* returns s.data directly (already NUL-terminated) */

x_string *xstd_box_string(x_string s);        /* heap copy, for array<string>/map<K,string> storage */
x_string xstd_unbox_string(void *p);

#endif /* X_RUNTIME_H */
