/* util.h - small shared utilities used across the X compiler.
 *
 * Everything here is deliberately minimal: a growable string buffer
 * (StrBuf), a growable pointer array (PtrVec), an allocation-failure-safe
 * malloc/realloc wrapper, and a single global diagnostics list used to
 * report lexer/parser/semantic errors with file:line:col information.
 */
#ifndef X_UTIL_H
#define X_UTIL_H

#include <stddef.h>
#include <stdio.h>
#include <stdbool.h>

/* ---- allocation helpers (abort on OOM; a compiler has nothing sane to
 * do if malloc fails, so we fail loudly instead of propagating NULLs
 * through code that never checks for them). ---- */
/* Run a shell command / read its output. On Windows cmd.exe strips the first and
 * last quote of a command that starts with a quote (and has more than two), which
 * breaks `"tcc.exe" -I"dir" ...`; these wrap the command in one extra pair. */
int x_system(const char *cmd);
FILE *x_popen(const char *cmd, const char *mode);
int x_pclose(FILE *f);

void *xmalloc(size_t n);
void *xrealloc(void *p, size_t n);
char *xstrdup(const char *s);
char *xstrndup(const char *s, size_t n);

/* ---- StrBuf: growable string buffer ---- */
typedef struct {
    char *data;
    size_t len;
    size_t cap;
} StrBuf;

void sb_init(StrBuf *sb);
void sb_free(StrBuf *sb);
void sb_append(StrBuf *sb, const char *s);
void sb_append_n(StrBuf *sb, const char *s, size_t n);
void sb_append_char(StrBuf *sb, char c);
void sb_appendf(StrBuf *sb, const char *fmt, ...);
char *sb_take(StrBuf *sb); /* returns owned string, resets buf (caller frees) */

/* ---- PtrVec: growable array of void* ---- */
typedef struct {
    void **items;
    size_t len;
    size_t cap;
} PtrVec;

void pv_init(PtrVec *v);
void pv_push(PtrVec *v, void *item);
void pv_free(PtrVec *v);

/* ---- Diagnostics ---- */
typedef struct {
    char *file;
    int line;
    int col;
    char *message;
    bool is_warning;
} Diagnostic;

/* Global diagnostics sink. A compiler process handles exactly one
 * compilation at a time, so a single global list keeps error-reporting
 * calls lightweight everywhere instead of threading a context pointer
 * through every function signature. */
extern Diagnostic *g_diags;
extern size_t g_diags_len, g_diags_cap;

void diag_error(const char *file, int line, int col, const char *fmt, ...);
void diag_warning(const char *file, int line, int col, const char *fmt, ...);
bool diag_has_errors(void);
void diag_print_all(void);
void diag_reset(void);

#endif /* X_UTIL_H */
