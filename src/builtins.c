#include "builtins.h"
#include "type.h"
#include <string.h>
#include <stdarg.h>
#include <stdlib.h>

const char *BUILTIN_STD_MODULE_NAMES[] = {
    "io", "string", "array", "map", "mem", "os", "fs", "path", "random",
    "http", "zip", "sqlite3", "test", "sync", NULL
};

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

/* Builds and registers a builtin free function `name` (X-facing) that
 * lowers to the C symbol `c_name`, taking `n` parameter types (varargs)
 * and returning `ret`. */
static void def_fn(Scope *mod, const char *name, const char *c_name, Type *ret, int n, ...) {
    Symbol *fn = sym_new(SYM_FN, name);
    fn->is_builtin = true;
    fn->builtin_c_name = xstrdup(c_name);
    fn->ret_type = ret;
    va_list ap;
    va_start(ap, n);
    for (int i = 0; i < n; i++) {
        Type *pt = va_arg(ap, Type *);
        pv_push(&fn->param_types, pt);
        pv_push(&fn->param_names, xstrdup("_"));
    }
    va_end(ap);
    scope_define(mod, fn);
}

static Symbol *module_new(const char *std_name) {
    Symbol *m = sym_new(SYM_MODULE, std_name);
    m->module_scope = scope_new(NULL);
    m->std_module_name = xstrdup(std_name);
    return m;
}

#define T(tag) type_prim(tag)
#define PTR(inner) type_pointer(inner)
#define ARR(elem) type_array(elem)

static Symbol *build_io(void) {
    Symbol *m = module_new("io");
    /* println/print/eprintln are polymorphic and special-cased in
     * sema.c/codegen.c (dispatched on the resolved argument type), so we
     * still register *a* signature here (string) purely so plain
     * `io::println` shows up during diagnostics / unknown-symbol checks;
     * the special-case path never actually calls through builtin_c_name
     * for these three. */
    def_fn(m->module_scope, "println", "xstd_io_println_str", T(T_VOID), 1, T(T_STRING));
    def_fn(m->module_scope, "print", "xstd_io_print_str", T(T_VOID), 1, T(T_STRING));
    def_fn(m->module_scope, "eprintln", "xstd_io_eprintln_str", T(T_VOID), 1, T(T_STRING));
    def_fn(m->module_scope, "read_line", "xstd_io_read_line", T(T_STRING), 0);
    return m;
}

static Symbol *build_string(void) {
    Symbol *m = module_new("string");
    def_fn(m->module_scope, "len", "xstd_string_len", T(T_INT), 1, T(T_STRING));
    def_fn(m->module_scope, "upper", "xstd_string_upper", T(T_STRING), 1, T(T_STRING));
    def_fn(m->module_scope, "lower", "xstd_string_lower", T(T_STRING), 1, T(T_STRING));
    def_fn(m->module_scope, "trim", "xstd_string_trim", T(T_STRING), 1, T(T_STRING));
    def_fn(m->module_scope, "contains", "xstd_string_contains", T(T_BOOL), 2, T(T_STRING), T(T_STRING));
    def_fn(m->module_scope, "starts_with", "xstd_string_starts_with", T(T_BOOL), 2, T(T_STRING), T(T_STRING));
    def_fn(m->module_scope, "ends_with", "xstd_string_ends_with", T(T_BOOL), 2, T(T_STRING), T(T_STRING));
    def_fn(m->module_scope, "split", "xstd_string_split", ARR(T(T_STRING)), 2, T(T_STRING), T(T_STRING));
    def_fn(m->module_scope, "substring", "xstd_string_substring", T(T_STRING), 3, T(T_STRING), T(T_INT), T(T_INT));
    def_fn(m->module_scope, "concat", "xstd_string_concat", T(T_STRING), 2, T(T_STRING), T(T_STRING));
    def_fn(m->module_scope, "index_of", "xstd_string_index_of", T(T_INT), 2, T(T_STRING), T(T_STRING));
    def_fn(m->module_scope, "replace", "xstd_string_replace", T(T_STRING), 3, T(T_STRING), T(T_STRING), T(T_STRING));
    def_fn(m->module_scope, "to_int", "xstd_string_to_int", T(T_INT), 1, T(T_STRING));
    def_fn(m->module_scope, "to_float", "xstd_string_to_float", T(T_FLOAT), 1, T(T_STRING));
    def_fn(m->module_scope, "from_int", "xstd_string_from_int", T(T_STRING), 1, T(T_INT));
    def_fn(m->module_scope, "from_float", "xstd_string_from_float", T(T_STRING), 1, T(T_FLOAT));
    return m;
}

/* array / map / io(println family) / mem::free are generic and handled
 * as special cases in sema.c and codegen.c; we still register the module
 * (with an empty or partial scope) so `@import("std/array")` etc. binds
 * to *something* and unknown-member diagnostics still work for typos. */
static Symbol *build_array(void) {
    Symbol *m = module_new("array");
    return m;
}
static Symbol *build_map(void) {
    Symbol *m = module_new("map");
    return m;
}

static Symbol *build_mem(void) {
    Symbol *m = module_new("mem");
    def_fn(m->module_scope, "alloc", "xstd_mem_alloc", PTR(T(T_UINT8)), 1, T(T_INT));
    /* free() is generic over pointer type; special-cased in sema/codegen. */
    return m;
}

static Symbol *build_os(void) {
    Symbol *m = module_new("os");
    def_fn(m->module_scope, "args", "xstd_os_args", ARR(T(T_STRING)), 0);
    def_fn(m->module_scope, "env", "xstd_os_env", T(T_STRING), 1, T(T_STRING));
    def_fn(m->module_scope, "exit", "xstd_os_exit", T(T_VOID), 1, T(T_INT));
    def_fn(m->module_scope, "platform", "xstd_os_platform", T(T_STRING), 0);
    return m;
}

static Symbol *build_fs(void) {
    Symbol *m = module_new("fs");
    def_fn(m->module_scope, "exists", "xstd_fs_exists", T(T_BOOL), 1, T(T_STRING));
    def_fn(m->module_scope, "read", "xstd_fs_read", T(T_STRING), 1, T(T_STRING));
    def_fn(m->module_scope, "write", "xstd_fs_write", T(T_BOOL), 2, T(T_STRING), T(T_STRING));
    def_fn(m->module_scope, "append", "xstd_fs_append", T(T_BOOL), 2, T(T_STRING), T(T_STRING));
    def_fn(m->module_scope, "remove", "xstd_fs_remove", T(T_BOOL), 1, T(T_STRING));
    def_fn(m->module_scope, "mkdir", "xstd_fs_mkdir", T(T_BOOL), 1, T(T_STRING));
    def_fn(m->module_scope, "is_dir", "xstd_fs_is_dir", T(T_BOOL), 1, T(T_STRING));
    def_fn(m->module_scope, "list_dir", "xstd_fs_list_dir", ARR(T(T_STRING)), 1, T(T_STRING));
    return m;
}

static Symbol *build_path(void) {
    Symbol *m = module_new("path");
    def_fn(m->module_scope, "join", "xstd_path_join", T(T_STRING), 2, T(T_STRING), T(T_STRING));
    def_fn(m->module_scope, "basename", "xstd_path_basename", T(T_STRING), 1, T(T_STRING));
    def_fn(m->module_scope, "dirname", "xstd_path_dirname", T(T_STRING), 1, T(T_STRING));
    def_fn(m->module_scope, "ext", "xstd_path_ext", T(T_STRING), 1, T(T_STRING));
    def_fn(m->module_scope, "abs", "xstd_path_abs", T(T_STRING), 1, T(T_STRING));
    return m;
}

static Symbol *build_random(void) {
    Symbol *m = module_new("random");
    def_fn(m->module_scope, "int", "xstd_random_int", T(T_INT), 2, T(T_INT), T(T_INT));
    def_fn(m->module_scope, "float", "xstd_random_float", T(T_FLOAT), 0);
    def_fn(m->module_scope, "seed", "xstd_random_seed", T(T_VOID), 1, T(T_INT));
    return m;
}

static Symbol *build_http(void) {
    Symbol *m = module_new("http");
    def_fn(m->module_scope, "get", "xstd_http_get", T(T_STRING), 1, T(T_STRING));
    def_fn(m->module_scope, "post", "xstd_http_post", T(T_STRING), 2, T(T_STRING), T(T_STRING));
    def_fn(m->module_scope, "download", "xstd_http_download", T(T_BOOL), 2, T(T_STRING), T(T_STRING));
    return m;
}

static Symbol *build_zip(void) {
    Symbol *m = module_new("zip");
    def_fn(m->module_scope, "compress", "xstd_zip_compress", T(T_STRING), 1, T(T_STRING));
    def_fn(m->module_scope, "decompress", "xstd_zip_decompress", T(T_STRING), 1, T(T_STRING));
    def_fn(m->module_scope, "pack", "xstd_zip_pack", T(T_BOOL), 2, T(T_STRING), T(T_STRING));
    def_fn(m->module_scope, "unpack", "xstd_zip_unpack", T(T_BOOL), 2, T(T_STRING), T(T_STRING));
    return m;
}

static Symbol *build_sync(void) {
    Symbol *m = module_new("sync");
    /* chan/send/recv/close/drained are generic and handled by sema/codegen */
    def_fn(m->module_scope, "join", "xstd_sync_join", T(T_VOID), 1, T(T_INT));
    def_fn(m->module_scope, "sleep_ms", "xstd_sync_sleep_ms", T(T_VOID), 1, T(T_INT));
    def_fn(m->module_scope, "mutex", "xstd_sync_mutex", T(T_INT), 0);
    def_fn(m->module_scope, "lock", "xstd_sync_lock", T(T_VOID), 1, T(T_INT));
    def_fn(m->module_scope, "unlock", "xstd_sync_unlock", T(T_VOID), 1, T(T_INT));
    return m;
}

static Symbol *build_test(void) {
    Symbol *m = module_new("test");
    def_fn(m->module_scope, "assert", "xstd_test_assert", T(T_VOID), 2, T(T_BOOL), T(T_STRING));
    def_fn(m->module_scope, "eq_int", "xstd_test_eq_int", T(T_VOID), 3, T(T_INT), T(T_INT), T(T_STRING));
    def_fn(m->module_scope, "eq_str", "xstd_test_eq_str", T(T_VOID), 3, T(T_STRING), T(T_STRING), T(T_STRING));
    return m;
}

static Symbol *build_sqlite3(void) {
    Symbol *m = module_new("sqlite3");
    def_fn(m->module_scope, "open", "xstd_sqlite3_open", PTR(T(T_UINT8)), 1, T(T_STRING));
    def_fn(m->module_scope, "close", "xstd_sqlite3_close", T(T_VOID), 1, PTR(T(T_UINT8)));
    def_fn(m->module_scope, "exec", "xstd_sqlite3_exec", T(T_BOOL), 2, PTR(T(T_UINT8)), T(T_STRING));
    def_fn(m->module_scope, "query_int", "xstd_sqlite3_query_int", T(T_INT), 2, PTR(T(T_UINT8)), T(T_STRING));
    def_fn(m->module_scope, "query_string", "xstd_sqlite3_query_string", T(T_STRING), 2, PTR(T(T_UINT8)), T(T_STRING));
    return m;
}

Symbol *builtins_lookup_std_module(const char *dotted_name) {
    if (strncmp(dotted_name, "std.", 4) != 0) return NULL;
    const char *short_name = dotted_name + 4;
    if (strcmp(short_name, "io") == 0) return build_io();
    if (strcmp(short_name, "string") == 0) return build_string();
    if (strcmp(short_name, "array") == 0) return build_array();
    if (strcmp(short_name, "map") == 0) return build_map();
    if (strcmp(short_name, "mem") == 0) return build_mem();
    if (strcmp(short_name, "os") == 0) return build_os();
    if (strcmp(short_name, "fs") == 0) return build_fs();
    if (strcmp(short_name, "path") == 0) return build_path();
    if (strcmp(short_name, "random") == 0) return build_random();
    if (strcmp(short_name, "http") == 0) return build_http();
    if (strcmp(short_name, "zip") == 0) return build_zip();
    if (strcmp(short_name, "sqlite3") == 0) return build_sqlite3();
    if (strcmp(short_name, "test") == 0) return build_test();
    if (strcmp(short_name, "sync") == 0) return build_sync();
    return NULL;
}
