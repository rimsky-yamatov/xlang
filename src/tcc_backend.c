#if !defined(_WIN32)
#define _DEFAULT_SOURCE
#endif

#include "tcc_backend.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#if defined(_WIN32)
#include <windows.h>
#include <direct.h>
#define X_MKDIR_P(p) _mkdir(p)
#define X_SEP "\\"
#else
#include <unistd.h>
#define X_MKDIR_P(p) mkdir(p, 0755)
#define X_SEP "/"
#endif

static bool path_exists(const char *p) {
    struct stat st;
    return stat(p, &st) == 0;
}
static bool is_executable_file(const char *p) {
#if defined(_WIN32)
    return path_exists(p);
#else
    return access(p, X_OK) == 0;
#endif
}

/* wraps `s` in double quotes for use in a shell command line. On POSIX,
 * also backslash-escapes embedded '"' and '\\'. On Windows, backslash is
 * the path separator and must NOT be escaped (cmd.exe and the invoked
 * program's own argv parsing both treat a lone '\\' as literal); only
 * embedded '"' needs doubling there. Good enough for ordinary project
 * paths; exotic shell metacharacters in a path are out of scope for
 * this build tool. */
static char *shell_quote(const char *s) {
    StrBuf sb; sb_init(&sb);
    sb_append_char(&sb, '"');
    for (const char *p = s; *p; p++) {
#if defined(_WIN32)
        if (*p == '"') sb_append_char(&sb, '\\');
#else
        if (*p == '"' || *p == '\\') sb_append_char(&sb, '\\');
#endif
        sb_append_char(&sb, *p);
    }
    sb_append_char(&sb, '"');
    return sb_take(&sb);
}

char *x_home_dir(void) {
    const char *env = getenv("X_HOME");
    if (env && *env) return xstrdup(env);
#if defined(_WIN32)
    const char *home = getenv("USERPROFILE");
    if (!home) home = ".";
    StrBuf sb; sb_init(&sb);
    sb_append(&sb, home);
    sb_append(&sb, "\\.xlang");
    return sb_take(&sb);
#else
    const char *home = getenv("HOME");
    if (!home) home = ".";
    StrBuf sb; sb_init(&sb);
    sb_append(&sb, home);
    sb_append(&sb, "/.xlang");
    return sb_take(&sb);
#endif
}

static bool run_shell(const char *cmd) {
    fprintf(stderr, "  $ %s\n", cmd);
    int rc = x_system(cmd);
    return rc == 0;
}

#if defined(_WIN32)
static char *self_exe_dir(void) {
    char buf[1024];
    DWORD n = GetModuleFileNameA(NULL, buf, sizeof(buf));
    if (n == 0 || n >= sizeof(buf)) return NULL;
    for (int i = (int)n - 1; i >= 0; i--) {
        if (buf[i] == '\\' || buf[i] == '/') { buf[i] = '\0'; return xstrdup(buf); }
    }
    return NULL;
}
#else
static char *self_exe_dir(void) {
    char buf[1024];
    ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (n <= 0) return NULL;
    buf[n] = '\0';
    for (ssize_t i = n - 1; i >= 0; i--) {
        if (buf[i] == '/') { buf[i] = '\0'; return xstrdup(buf); }
    }
    return NULL;
}
#endif

char *x_runtime_dir(void) {
    const char *env = getenv("X_RUNTIME_DIR");
    if (env && *env) return xstrdup(env);
    char *dir = self_exe_dir();
    if (dir) {
        const char *candidates[] = { "runtime", "../runtime", "../share/xlang/runtime" };
        for (size_t i = 0; i < sizeof(candidates) / sizeof(candidates[0]); i++) {
            char buf[1200];
            snprintf(buf, sizeof(buf), "%s/%s", dir, candidates[i]);
            char probe[1300];
            snprintf(probe, sizeof(probe), "%s/xruntime.h", buf);
            if (path_exists(probe)) { free(dir); return xstrdup(buf); }
        }
        free(dir);
    }
#ifdef X_DEFAULT_RUNTIME_DIR
    if (path_exists(X_DEFAULT_RUNTIME_DIR "/xruntime.h")) return xstrdup(X_DEFAULT_RUNTIME_DIR);
#endif
    return xstrdup("runtime"); /* last resort: relative to cwd */
}

/* Locates the bundled toolchain root: $X_TOOLCHAIN_DIR, else
 * <exe>/toolchain, <exe>/../toolchain or <exe>/../share/xlang/toolchain. */
static char *toolchain_root(void) {
    const char *env = getenv("X_TOOLCHAIN_DIR");
    if (env && *env) return xstrdup(env);
    char *dir = self_exe_dir();
    if (dir) {
        const char *cands[] = { "toolchain", "../toolchain", "../share/xlang/toolchain" };
        for (size_t i = 0; i < sizeof(cands) / sizeof(cands[0]); i++) {
            char buf[1200];
            snprintf(buf, sizeof(buf), "%s" X_SEP "%s", dir, cands[i]);
            if (path_exists(buf)) { free(dir); return xstrdup(buf); }
        }
        free(dir);
    }
#ifdef X_DEFAULT_TOOLCHAIN_DIR
    if (path_exists(X_DEFAULT_TOOLCHAIN_DIR)) return xstrdup(X_DEFAULT_TOOLCHAIN_DIR);
#endif
    return NULL;
}

/* X bundles TinyCC as a git submodule (third_party/tinycc) that `make`
 * builds into toolchain/tcc. There is no download/auto-install step: the
 * compiler X drives is always the one shipped with X (override with
 * $X_TCC to test another build). */
TccInfo tcc_locate(void) {
    TccInfo info; info.found = false; info.exe_path = NULL; info.root_dir = NULL;

    const char *override = getenv("X_TCC");
    if (override && *override) {
        info.found = true;
        info.exe_path = xstrdup(override);
        return info;
    }

    char *root = toolchain_root();
    if (!root) return info;
    char candidate[1400];
#if defined(_WIN32)
    snprintf(candidate, sizeof(candidate), "%s" X_SEP "tcc" X_SEP "tcc.exe", root);
    if (is_executable_file(candidate)) {
        info.found = true;
        info.exe_path = xstrdup(candidate);
        char dirbuf[1400];
        snprintf(dirbuf, sizeof(dirbuf), "%s" X_SEP "tcc", root);
        info.root_dir = xstrdup(dirbuf);
    }
#else
    snprintf(candidate, sizeof(candidate), "%s/tcc/bin/tcc", root);
    if (is_executable_file(candidate)) {
        info.found = true;
        info.exe_path = xstrdup(candidate);
        char dirbuf[1400];
        snprintf(dirbuf, sizeof(dirbuf), "%s/tcc/lib/tcc", root);
        info.root_dir = xstrdup(dirbuf);
    }
#endif
    free(root);
    return info;
}

typedef struct { const char *mod; const char *c_file; const char *lib; } ModuleMap;
static const ModuleMap MODULE_MAP[] = {
    {"io", "std_io.c", NULL},
    {"string", "std_string.c", NULL},
    {"array", "std_collections.c", NULL},
    {"map", "std_collections.c", NULL},
    {"mem", "std_mem.c", NULL},
    {"os", "std_os.c", NULL},
    {"fs", "std_fs.c", NULL},
    {"path", "std_path.c", NULL},
    {"random", "std_random.c", NULL},
    {"http", "std_http.c", "curl"},
    {"zip", "std_zip.c", "z"},
    {"sqlite3", "std_sqlite3.c", "sqlite3"},
    {"test", "std_test.c", NULL},
#if defined(_WIN32)
    {"sync", "std_sync.c", NULL},
#else
    {"sync", "std_sync.c", "pthread"},
#endif
};
#define MODULE_MAP_N (sizeof(MODULE_MAP) / sizeof(MODULE_MAP[0]))

const char *std_module_c_file(const char *mod) {
    for (size_t i = 0; i < MODULE_MAP_N; i++)
        if (strcmp(MODULE_MAP[i].mod, mod) == 0) return MODULE_MAP[i].c_file;
    return NULL;
}

bool tcc_compile(const TccInfo *tcc, const char *c_file, const char *output_binary,
                  const char *runtime_dir, PtrVec *used_std_modules, bool release_mode) {
    StrBuf files; sb_init(&files);
    StrBuf libs; sb_init(&libs);
    sb_appendf(&files, " %s/xruntime.c", runtime_dir); /* core types, always needed */

    /* array/map literals and string `+` concatenation are core language
     * features reachable with no explicit @import, so their runtime
     * files are always linked in; everything else is linked only when
     * the program actually imports that std module. */
    bool included[MODULE_MAP_N]; memset(included, 0, sizeof(included));
    for (size_t i = 0; i < MODULE_MAP_N; i++) {
        if (strcmp(MODULE_MAP[i].mod, "array") == 0 || strcmp(MODULE_MAP[i].mod, "map") == 0 ||
            strcmp(MODULE_MAP[i].mod, "string") == 0) included[i] = true;
    }
    for (size_t u = 0; u < used_std_modules->len; u++) {
        const char *name = used_std_modules->items[u];
        for (size_t i = 0; i < MODULE_MAP_N; i++)
            if (strcmp(MODULE_MAP[i].mod, name) == 0) included[i] = true;
    }
    PtrVec seen_files; pv_init(&seen_files);
    for (size_t i = 0; i < MODULE_MAP_N; i++) {
        if (!included[i]) continue;
        bool dup = false;
        for (size_t j = 0; j < seen_files.len; j++) if (strcmp((char *)seen_files.items[j], MODULE_MAP[i].c_file) == 0) dup = true;
        if (dup) continue;
        pv_push(&seen_files, (void *)MODULE_MAP[i].c_file);
        /* the project's own copy (expansion/std/<module>/) wins over the toolchain's */
        char local[600];
        snprintf(local, sizeof(local), "expansion/std/%s/%s", MODULE_MAP[i].mod, MODULE_MAP[i].c_file);
        if (path_exists(local)) sb_appendf(&files, " %s", local);
        else sb_appendf(&files, " %s/%s", runtime_dir, MODULE_MAP[i].c_file);
        if (MODULE_MAP[i].lib) sb_appendf(&libs, " -l%s", MODULE_MAP[i].lib);
    }
    pv_free(&seen_files);

    StrBuf cmd; sb_init(&cmd);
    char *q_tcc = shell_quote(tcc->exe_path);
    sb_append(&cmd, q_tcc);
    free(q_tcc);
    if (tcc->root_dir) { char *q = shell_quote(tcc->root_dir); sb_appendf(&cmd, " -B%s", q); free(q); }
    for (size_t i = 0; i < MODULE_MAP_N; i++) {
        if (!included[i]) continue;
        char localdir[300];
        snprintf(localdir, sizeof(localdir), "expansion/std/%s", MODULE_MAP[i].mod);
        if (path_exists(localdir)) sb_appendf(&cmd, " -I%s", localdir);
    }
    sb_appendf(&cmd, " -I%s", runtime_dir);
    if (release_mode) sb_append(&cmd, " -O2");
    sb_append(&cmd, " -Wall");

    char *qc = shell_quote(c_file);
    char *qo = shell_quote(output_binary);
#if defined(_WIN32)
    sb_appendf(&cmd, " %s%s -o %s%s", qc, files.data, qo, libs.data);   /* TinyCC for Windows has no libm */
#else
    sb_appendf(&cmd, " %s%s -o %s -lm%s", qc, files.data, qo, libs.data);
#endif
    free(qc); free(qo);

    bool ok = run_shell(cmd.data);
    sb_free(&files); sb_free(&libs); sb_free(&cmd);
    return ok;
}
