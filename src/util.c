#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#endif
#include "util.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

void *xmalloc(size_t n) {
    void *p = malloc(n ? n : 1);
    if (!p) {
        fprintf(stderr, "x: out of memory (requested %zu bytes)\n", n);
        exit(1);
    }
    return p;
}

void *xrealloc(void *p, size_t n) {
    void *r = realloc(p, n ? n : 1);
    if (!r) {
        fprintf(stderr, "x: out of memory (requested %zu bytes)\n", n);
        exit(1);
    }
    return r;
}

char *xstrdup(const char *s) {
    size_t n = strlen(s);
    char *r = xmalloc(n + 1);
    memcpy(r, s, n + 1);
    return r;
}

char *xstrndup(const char *s, size_t n) {
    char *r = xmalloc(n + 1);
    memcpy(r, s, n);
    r[n] = '\0';
    return r;
}

/* ---------------- StrBuf ---------------- */

void sb_init(StrBuf *sb) {
    sb->cap = 64;
    sb->len = 0;
    sb->data = xmalloc(sb->cap);
    sb->data[0] = '\0';
}

void sb_free(StrBuf *sb) {
    free(sb->data);
    sb->data = NULL;
    sb->len = sb->cap = 0;
}

static void sb_reserve(StrBuf *sb, size_t extra) {
    if (sb->len + extra + 1 <= sb->cap) return;
    size_t newcap = sb->cap ? sb->cap : 64;
    while (newcap < sb->len + extra + 1) newcap *= 2;
    sb->data = xrealloc(sb->data, newcap);
    sb->cap = newcap;
}

void sb_append_n(StrBuf *sb, const char *s, size_t n) {
    sb_reserve(sb, n);
    memcpy(sb->data + sb->len, s, n);
    sb->len += n;
    sb->data[sb->len] = '\0';
}

void sb_append(StrBuf *sb, const char *s) {
    sb_append_n(sb, s, strlen(s));
}

void sb_append_char(StrBuf *sb, char c) {
    sb_reserve(sb, 1);
    sb->data[sb->len++] = c;
    sb->data[sb->len] = '\0';
}

void sb_appendf(StrBuf *sb, const char *fmt, ...) {
    va_list ap, ap2;
    va_start(ap, fmt);
    va_copy(ap2, ap);
    int need = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (need < 0) { va_end(ap2); return; }
    sb_reserve(sb, (size_t)need);
    vsnprintf(sb->data + sb->len, (size_t)need + 1, fmt, ap2);
    va_end(ap2);
    sb->len += (size_t)need;
}

char *sb_take(StrBuf *sb) {
    char *r = sb->data;
    sb->data = NULL;
    sb->len = sb->cap = 0;
    return r;
}

/* ---------------- PtrVec ---------------- */

void pv_init(PtrVec *v) {
    v->cap = 4;
    v->len = 0;
    v->items = xmalloc(sizeof(void *) * v->cap);
}

void pv_push(PtrVec *v, void *item) {
    if (v->len >= v->cap) {
        v->cap *= 2;
        v->items = xrealloc(v->items, sizeof(void *) * v->cap);
    }
    v->items[v->len++] = item;
}

void pv_free(PtrVec *v) {
    free(v->items);
    v->items = NULL;
    v->len = v->cap = 0;
}

/* ---------------- Diagnostics ---------------- */

Diagnostic *g_diags = NULL;
size_t g_diags_len = 0, g_diags_cap = 0;

static void diag_push(const char *file, int line, int col, bool warn, const char *fmt, va_list ap) {
    if (g_diags_len >= g_diags_cap) {
        g_diags_cap = g_diags_cap ? g_diags_cap * 2 : 8;
        g_diags = xrealloc(g_diags, sizeof(Diagnostic) * g_diags_cap);
    }
    va_list ap2;
    va_copy(ap2, ap);
    int need = vsnprintf(NULL, 0, fmt, ap);
    char *msg = xmalloc((size_t)need + 1);
    vsnprintf(msg, (size_t)need + 1, fmt, ap2);
    va_end(ap2);

    Diagnostic *d = &g_diags[g_diags_len++];
    d->file = file ? xstrdup(file) : xstrdup("<unknown>");
    d->line = line;
    d->col = col;
    d->message = msg;
    d->is_warning = warn;
}

void diag_error(const char *file, int line, int col, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    diag_push(file, line, col, false, fmt, ap);
    va_end(ap);
}

void diag_warning(const char *file, int line, int col, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    diag_push(file, line, col, true, fmt, ap);
    va_end(ap);
}

bool diag_has_errors(void) {
    for (size_t i = 0; i < g_diags_len; i++)
        if (!g_diags[i].is_warning) return true;
    return false;
}

void diag_print_all(void) {
    for (size_t i = 0; i < g_diags_len; i++) {
        Diagnostic *d = &g_diags[i];
        fprintf(stderr, "%s:%d:%d: %s: %s\n", d->file, d->line, d->col,
                d->is_warning ? "warning" : "error", d->message);
    }
}

void diag_reset(void) {
    for (size_t i = 0; i < g_diags_len; i++) {
        free(g_diags[i].file);
        free(g_diags[i].message);
    }
    g_diags_len = 0;
}

#if defined(_WIN32)
static char *wrap_cmd(const char *cmd) {
    StrBuf sb; sb_init(&sb);
    sb_append_char(&sb, '"'); sb_append(&sb, cmd); sb_append_char(&sb, '"');
    return sb_take(&sb);
}
int x_system(const char *cmd) { char *w = wrap_cmd(cmd); int rc = system(w); free(w); return rc; }
FILE *x_popen(const char *cmd, const char *mode) { char *w = wrap_cmd(cmd); FILE *f = _popen(w, mode); free(w); return f; }
int x_pclose(FILE *f) { return _pclose(f); }
#else
int x_system(const char *cmd) { return system(cmd); }
FILE *x_popen(const char *cmd, const char *mode) { return popen(cmd, mode); }
int x_pclose(FILE *f) { return pclose(f); }
#endif
