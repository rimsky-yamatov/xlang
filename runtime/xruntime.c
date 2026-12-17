#include "xruntime.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void *xrt_alloc(size_t n) {
    void *p = calloc(1, n ? n : 1);
    if (!p) { fprintf(stderr, "x runtime: out of memory (requested %zu bytes)\n", n); exit(1); }
    return p;
}
void *const *x_vt_lookup(const void *obj, int iface_id) {
    if (!obj) { fprintf(stderr, "x runtime: method call on a null interface value\n"); exit(1); }
    const x_typeinfo *ti = *(const x_typeinfo *const *)obj;
    for (const x_ifacemap *m = ti->ifaces; m && m->vt; m++)
        if (m->id == iface_id) return m->vt;
    fprintf(stderr, "x runtime: %s does not implement the requested interface\n", ti->name);
    exit(1);
    return NULL;
}
void xrt_null_panic(const char *file, int line) {
    fprintf(stderr, "x runtime: unwrapped a null value (x!) at %s:%d\n", file, line);
    exit(1);
}
void *xrt_realloc(void *p, size_t n) {
    void *r = realloc(p, n ? n : 1);
    if (!r) { fprintf(stderr, "x runtime: out of memory (requested %zu bytes)\n", n); exit(1); }
    return r;
}

static int g_argc = 0;
static char **g_argv = NULL;
void xrt_set_args(int argc, char **argv) { g_argc = argc; g_argv = argv; }
int xrt_argc(void) { return g_argc; }
char **xrt_argv(void) { return g_argv; }

x_string xstr_from_bytes(const char *s, int64_t len) {
    char *buf = xrt_alloc((size_t)len + 1);
    if (len > 0) memcpy(buf, s, (size_t)len);
    buf[len] = '\0';
    x_string r; r.data = buf; r.len = len;
    return r;
}
x_string xstr_from_cstr(const char *s) { return xstr_from_bytes(s, (int64_t)strlen(s)); }
char *xstr_to_cstr(x_string s) { return s.data; }

x_string *xstd_box_string(x_string s) {
    x_string *b = xrt_alloc(sizeof(x_string));
    *b = xstr_from_bytes(s.data, s.len);
    return b;
}
x_string xstd_unbox_string(void *p) {
    if (!p) { x_string e; e.data = ""; e.len = 0; return e; }
    return *(x_string *)p;
}
