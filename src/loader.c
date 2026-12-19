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
#include <dirent.h>
#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

typedef struct {
    PtrVec loaded_keys; /* char*, canonicalized paths already loaded (cycle/dup guard) */
    PtrVec programs;    /* Node* ND_PROGRAM, one per loaded file, in load order */
    PtrVec loaded_mods; /* char*, module paths already loaded */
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

/* ---------------------------------------------------------------------
 * Modules. A module is a file (a/b.x) or a folder (a/b/, all .x files
 * directly inside it form one module). Its name is its path below one of
 * the search roots:
 *   1. the directory of the entry file (normally <project>/src)
 *   2. <project>/expansion  - "expansion" is NOT part of the module name,
 *      so expansion/std/io/ is the module "std/io"
 * The entry file itself is the unnamed root module.
 * --------------------------------------------------------------------- */

typedef struct {
    char *roots[2];
    int nroots;
} SearchRoots;

static SearchRoots g_roots;

static bool path_is_dir(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}
static bool path_is_file(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

static int cmp_str(const void *a, const void *b) { return strcmp(*(const char *const *)a, *(const char *const *)b); }

/* the .x files directly inside dir, sorted by name */
static void list_x_files(const char *dir, PtrVec *out) {
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        size_t n = strlen(ent->d_name);
        if (n > 2 && ent->d_name[n - 2] == '.' && ent->d_name[n - 1] == 'x') pv_push(out, xstrdup(ent->d_name));
    }
    closedir(d);
    if (out->len > 1) qsort(out->items, out->len, sizeof(void *), cmp_str);
}

static void load_file_as(Loader *ld, const char *path, const char *modpath);

/* Loads the module `spec`, found below the search roots. Returns false if
 * there is no such module. */
static bool load_module(Loader *ld, const char *spec) {
    for (size_t i = 0; i < ld->loaded_mods.len; i++)
        if (strcmp((char *)ld->loaded_mods.items[i], spec) == 0) return true;
    for (int r = 0; r < g_roots.nroots; r++) {
        char *as_file = join_path(g_roots.roots[r], spec);
        StrBuf fsb; sb_init(&fsb);
        sb_appendf(&fsb, "%s.x", as_file);
        char *as_dir = as_file;
        if (path_is_file(fsb.data)) {
            pv_push(&ld->loaded_mods, xstrdup(spec));
            load_file_as(ld, fsb.data, spec);
            sb_free(&fsb); free(as_file);
            return true;
        }
        if (path_is_dir(as_dir)) {
            PtrVec files; pv_init(&files);
            list_x_files(as_dir, &files);
            if (files.len > 0) {
                pv_push(&ld->loaded_mods, xstrdup(spec));
                for (size_t k = 0; k < files.len; k++) {
                    char *fp = join_path(as_dir, (char *)files.items[k]);
                    load_file_as(ld, fp, spec);
                    free(fp);
                }
                sb_free(&fsb); free(as_file);
                return true;
            }
        }
        sb_free(&fsb); free(as_file);
    }
    return false;
}

static bool is_std_spec(const char *spec) { return strcmp(spec, "std") == 0 || strncmp(spec, "std/", 4) == 0; }
static bool is_legacy_spec(const char *spec) {
    size_t n = strlen(spec);
    return strncmp(spec, "std.", 4) == 0 || (n > 2 && spec[n - 2] == '.' && spec[n - 1] == 'x');
}

static void load_file_as(Loader *ld, const char *path, const char *modpath) {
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

    char *mod = modpath ? xstrdup(modpath) : NULL;
    for (size_t i = 0; i < prog->list.len; i++) ((Node *)prog->list.items[i])->mod = mod;

    for (size_t i = 0; i < prog->list.len; i++) {
        Node *item = prog->list.items[i];
        if (!(item->kind == ND_LET && item->a && item->a->kind == ND_IMPORT)) continue;
        const char *spec = item->a->str;
        if (is_std_spec(spec) || is_legacy_spec(spec)) continue; /* standard library / reported by sema */
        if (!load_module(ld, spec))
            diag_error(item->a->file, item->a->line, item->a->col,
                       "module '%s' not found (looked for %s.x and %s/ below the project's src and expansion folders)",
                       spec, spec, spec);
    }
}

Node *load_program(const char *entry_path) {
    Loader ld;
    pv_init(&ld.loaded_keys);
    pv_init(&ld.programs);
    pv_init(&ld.loaded_mods);

    /* search roots: the entry file's folder (usually <project>/src) and
     * <project>/expansion, where <project> is the parent of a folder named src */
    char *entry_dir = dir_of(entry_path);
    const char *base = strrchr(entry_dir, '/');
    base = base ? base + 1 : entry_dir;
    char *project = (strcmp(base, "src") == 0) ? dir_of(entry_dir) : xstrdup(entry_dir);
    if (strcmp(entry_dir, "src") == 0) { free(project); project = xstrdup("."); }
    g_roots.roots[0] = entry_dir;
    g_roots.roots[1] = join_path(project, "expansion");
    g_roots.nroots = 2;
    free(project);

    load_file_as(&ld, entry_path, NULL);
    if (diag_has_errors()) return NULL;

    Node *merged = node_new(ND_PROGRAM, entry_path, 1, 1);
    for (size_t i = 0; i < ld.programs.len; i++) {
        Node *prog = ld.programs.items[i];
        for (size_t j = 0; j < prog->list.len; j++) pv_push(&merged->list, prog->list.items[j]);
    }
    return merged;
}
