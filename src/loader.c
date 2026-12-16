#if !defined(_WIN32)
#define _DEFAULT_SOURCE
#define _XOPEN_SOURCE 700
#endif

#include "loader.h"
#include "lexer.h"
#include "parser.h"
#include "util.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

typedef struct {
    PtrVec loaded_keys; /* char*, canonicalized paths already loaded (cycle/dup guard) */
    PtrVec programs;    /* Node* ND_PROGRAM, one per loaded file, in load order */
} Loader;

static char *read_whole_file(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    if (sz < 0) { fclose(f); return NULL; }
    fseek(f, 0, SEEK_SET);
    char *buf = xmalloc((size_t)sz + 1);
    size_t got = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    buf[got] = '\0';
    return buf;
}

static char *dir_of(const char *path) {
    const char *slash = strrchr(path, '/');
#if defined(_WIN32)
    const char *bslash = strrchr(path, '\\');
    if (bslash && (!slash || bslash > slash)) slash = bslash;
#endif
    if (!slash) return xstrdup(".");
    return xstrndup(path, (size_t)(slash - path));
}

static char *join_path(const char *dir, const char *rel) {
    if (rel[0] == '.' && rel[1] == '/') rel += 2;
    StrBuf sb; sb_init(&sb);
    sb_append(&sb, dir);
    sb_append_char(&sb, '/');
    sb_append(&sb, rel);
    return sb_take(&sb);
}

static char *canonical_key(const char *path) {
    char buf[PATH_MAX];
#if defined(_WIN32)
    /* best effort: on Windows, fall back to the raw path string as the key */
    (void)buf;
    return xstrdup(path);
#else
    if (realpath(path, buf)) return xstrdup(buf);
    return xstrdup(path);
#endif
}

static bool is_local_file_import(const char *spec) {
    size_t n = strlen(spec);
    return n > 2 && spec[n - 2] == '.' && spec[n - 1] == 'x';
}

static void load_recursive(Loader *ld, const char *path) {
    char *key = canonical_key(path);
    for (size_t i = 0; i < ld->loaded_keys.len; i++) {
        if (strcmp((char *)ld->loaded_keys.items[i], key) == 0) { free(key); return; }
    }
    pv_push(&ld->loaded_keys, key);

    char *content = read_whole_file(path);
    if (!content) {
        diag_error(path, 1, 1, "cannot open file '%s'", path);
        return;
    }
    char *owned_path = xstrdup(path);
    TokenList toks = lex(owned_path, content);
    Node *prog = parse(&toks, owned_path);
    pv_push(&ld->programs, prog);

    char *dir = dir_of(path);
    for (size_t i = 0; i < prog->list.len; i++) {
        Node *item = prog->list.items[i];
        if (item->kind == ND_LET && item->a && item->a->kind == ND_IMPORT && is_local_file_import(item->a->str)) {
            char *next_path = join_path(dir, item->a->str);
            load_recursive(ld, next_path);
            free(next_path);
        }
    }
    free(dir);
}

Node *load_program(const char *entry_path) {
    Loader ld;
    pv_init(&ld.loaded_keys);
    pv_init(&ld.programs);
    load_recursive(&ld, entry_path);
    if (diag_has_errors()) return NULL;

    Node *merged = node_new(ND_PROGRAM, entry_path, 1, 1);
    for (size_t i = 0; i < ld.programs.len; i++) {
        Node *prog = ld.programs.items[i];
        for (size_t j = 0; j < prog->list.len; j++) pv_push(&merged->list, prog->list.items[j]);
    }
    return merged;
}
