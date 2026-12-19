#if !defined(_WIN32)
#define _DEFAULT_SOURCE
#endif

#include "lexer.h"
#include "parser.h"
#include "loader.h"
#include "sema.h"
#include "codegen.h"
#include "tcc_backend.h"
#include "type.h"
#include "util.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define X_VERSION "0.1.0 (draft spec 0.2)"

#if defined(_WIN32)
#include <direct.h>
#define X_MKDIR(p) _mkdir(p)
#define X_PATH_SEP "\\"
#else
#include <unistd.h>
#define X_MKDIR(p) mkdir(p, 0755)
#define X_PATH_SEP "/"
#endif

static bool file_exists(const char *p) { struct stat st; return stat(p, &st) == 0; }
static bool is_dir(const char *p) {
    struct stat st;
    if (stat(p, &st) != 0) return false;
#if defined(_WIN32)
    return (st.st_mode & _S_IFDIR) != 0;
#else
    return S_ISDIR(st.st_mode);
#endif
}

static void mkdir_p(const char *path) {
    char *copy = xstrdup(path);
    for (char *p = copy + 1; *p; p++) {
        if (*p == '/' || *p == '\\') { char c = *p; *p = '\0'; if (!file_exists(copy)) X_MKDIR(copy); *p = c; }
    }
    if (!file_exists(copy)) X_MKDIR(copy);
    free(copy);
}

static char *read_file_or_die(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) { fprintf(stderr, "x: cannot open '%s'\n", path); exit(1); }
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    char *buf = xmalloc((size_t)sz + 1);
    size_t got = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    buf[got] = '\0';
    return buf;
}

static void write_file_or_die(const char *path, const char *content) {
    FILE *f = fopen(path, "wb");
    if (!f) { fprintf(stderr, "x: cannot write '%s'\n", path); exit(1); }
    fwrite(content, 1, strlen(content), f);
    fclose(f);
}

/* very small "key = value" reader, just enough to pull `name` out of
 * x.toml without pulling in a full TOML parser dependency. */
static char *toml_get_name(const char *toml_path) {
    if (!file_exists(toml_path)) return NULL;
    char *content = read_file_or_die(toml_path);
    char *result = NULL;
    char *line = strtok(content, "\n");
    while (line) {
        char *eq = strchr(line, '=');
        if (eq) {
            char key[64]; size_t klen = (size_t)(eq - line);
            while (klen > 0 && (line[klen - 1] == ' ' || line[klen - 1] == '\t')) klen--;
            if (klen < sizeof(key)) {
                memcpy(key, line, klen); key[klen] = '\0';
                if (strcmp(key, "name") == 0) {
                    char *v = eq + 1;
                    while (*v == ' ' || *v == '\t') v++;
                    char *start = v;
                    if (*start == '"') start++;
                    char *end = start + strlen(start);
                    while (end > start && (end[-1] == '"' || end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r')) end--;
                    result = xstrndup(start, (size_t)(end - start));
                }
            }
        }
        line = strtok(NULL, "\n");
    }
    free(content);
    return result;
}

/* Runs lex -> load -> parse -> sema, printing diagnostics. Returns the
 * SemaResult (ok=false on any error) and the merged program via *out_prog. */
static SemaResult analyze_entry(const char *entry_path, Node **out_prog) {
    diag_reset();
    type_system_init();
    Node *prog = load_program(entry_path);
    if (!prog) {
        diag_print_all();
        SemaResult empty; memset(&empty, 0, sizeof(empty)); empty.ok = false;
        return empty;
    }
    SemaResult r = sema_analyze(prog);
    diag_print_all();
    *out_prog = prog;
    return r;
}

static const char *find_entry(void) {
    static char buf[1024];
    snprintf(buf, sizeof(buf), "src%smain.x", X_PATH_SEP);
    if (file_exists(buf)) return buf;
    if (file_exists("main.x")) return "main.x";
    return NULL;
}

static char *project_output_name(void) {
    char *name = toml_get_name("x.toml");
    if (name) return name;
    return xstrdup("main");
}

/* Full pipeline: source -> executable. Returns the output binary path
 * (caller frees) or NULL on failure (diagnostics already printed). */
static char *do_build(const char *entry, bool release_mode, bool quiet) {
    Node *prog = NULL;
    SemaResult sema = analyze_entry(entry, &prog);
    if (!sema.ok) return NULL;

    char *c_code = codegen_generate(&sema);
    mkdir_p("build");
    char c_path[1024];
    snprintf(c_path, sizeof(c_path), "build%s_gen.c", X_PATH_SEP);
    write_file_or_die(c_path, c_code);
    free(c_code);

    if (!quiet) fprintf(stderr, "x: using bundled tcc...\n");
    TccInfo tcc = tcc_locate();
    if (!tcc.found) {
        fprintf(stderr, "x: bundled tcc not found. Build it with `make` (it is compiled from the\n"
                        "   third_party/tinycc submodule into toolchain/tcc), or set X_TCC/X_TOOLCHAIN_DIR.\n");
        return NULL;
    }

    char *runtime_dir = x_runtime_dir();
    char *out_name = project_output_name();
    char out_path[1024];
#if defined(_WIN32)
    snprintf(out_path, sizeof(out_path), "build%s%s.exe", X_PATH_SEP, out_name);
#else
    snprintf(out_path, sizeof(out_path), "build%s%s", X_PATH_SEP, out_name);
#endif
    free(out_name);

    if (!quiet) fprintf(stderr, "x: compiling with tcc...\n");
    bool ok = tcc_compile(&tcc, c_path, out_path, runtime_dir, &sema.used_std_modules, release_mode);
    free(runtime_dir);
    if (!ok) { fprintf(stderr, "x: build failed (tcc reported errors above)\n"); return NULL; }
    return xstrdup(out_path);
}

/* ---------------- commands ---------------- */

#include "builtins.h"
static void print_std_module_to(FILE *out, const char *short_name);

/* Copies the standard library into <root>/expansion/std/<module>/: the runtime
 * C source and header behind each module plus api.txt (its signatures).
 * Builds prefer these project-local copies, so they can be read and edited. */
static int install_std(const char *root) {
    type_system_init();
    char *rt = x_runtime_dir();
    int count = 0;
    for (int i = 0; BUILTIN_STD_MODULE_NAMES[i]; i++) {
        const char *mod = BUILTIN_STD_MODULE_NAMES[i];
        char dir[1024];
        snprintf(dir, sizeof(dir), "%s%sexpansion%sstd%s%s", root, X_PATH_SEP, X_PATH_SEP, X_PATH_SEP, mod);
        mkdir_p(dir);
        const char *cfile = std_module_c_file(mod);
        char hdr[64]; snprintf(hdr, sizeof(hdr), "std_%s.h", mod);
        const char *files[2] = { cfile, hdr };
        for (int k = 0; k < 2; k++) {
            if (!files[k]) continue;
            char src[1200]; snprintf(src, sizeof(src), "%s%s%s", rt, X_PATH_SEP, files[k]);
            if (!file_exists(src)) continue;
            char dst[1300]; snprintf(dst, sizeof(dst), "%s%s%s", dir, X_PATH_SEP, files[k]);
            char *content = read_file_or_die(src);
            write_file_or_die(dst, content);
            free(content);
        }
        char api[1300]; snprintf(api, sizeof(api), "%s%sapi.txt", dir, X_PATH_SEP);
        FILE *f = fopen(api, "wb");
        if (f) { print_std_module_to(f, mod); fclose(f); }
        count++;
    }
    free(rt);
    return count;
}

static int cmd_init(const char *name) {
    if (file_exists(name)) { fprintf(stderr, "x: '%s' already exists\n", name); return 1; }
    char buf[1024];
    snprintf(buf, sizeof(buf), "%s", name); mkdir_p(buf);
    snprintf(buf, sizeof(buf), "%s%ssrc", name, X_PATH_SEP); mkdir_p(buf);
    /* expansion/ holds the standard library (expansion/std/<module>/) and any
     * third-party extensions fetched with `x get`. */
    snprintf(buf, sizeof(buf), "%s%sexpansion", name, X_PATH_SEP); mkdir_p(buf);
    int nstd = install_std(name);
    snprintf(buf, sizeof(buf), "%s%s.gitignore", name, X_PATH_SEP);
    write_file_or_die(buf, "/build/\n");
    snprintf(buf, sizeof(buf), "%s%ssrc%smain.x", name, X_PATH_SEP, X_PATH_SEP);
    write_file_or_die(buf, "const io = @import(\"std/io\")\n\nfn main() {\n  io::println(\"Hello, World!\")\n}\n");
    snprintf(buf, sizeof(buf), "%s%sx.toml", name, X_PATH_SEP);
    char toml[256];
    /* `x new /tmp/app` names the project "app", not the whole path */
    const char *proj_name = name;
    for (const char *c = name; *c; c++) if ((*c == '/' || *c == '\\') && c[1]) proj_name = c + 1;
    snprintf(toml, sizeof(toml), "name = \"%s\"\nversion = \"0.1.0\"\n", proj_name);
    write_file_or_die(buf, toml);
    printf("Created new X project '%s'\n", name);
    printf("  expansion/std/ now holds the standard library (%d modules); `x std` lists their signatures\n", nstd);
    printf("  cd %s && x run\n", name);
    return 0;
}

static int cmd_build(bool release_mode) {
    const char *entry = find_entry();
    if (!entry) { fprintf(stderr, "x: no src/main.x found in this directory\n"); return 1; }
    char *out = do_build(entry, release_mode, false);
    if (!out) return 1;
    printf("x: built %s\n", out);
    free(out);
    return 0;
}

static int cmd_run(int argc, char **argv) {
    const char *entry = find_entry();
    if (!entry) { fprintf(stderr, "x: no src/main.x found in this directory\n"); return 1; }
    char *out = do_build(entry, false, true);
    if (!out) return 1;
    StrBuf cmd; sb_init(&cmd);
#if defined(_WIN32)
    sb_appendf(&cmd, "\"%s\"", out);
#else
    sb_appendf(&cmd, "'%s'", out);
#endif
    for (int i = 0; i < argc; i++) sb_appendf(&cmd, " \"%s\"", argv[i]);
    int rc = x_system(cmd.data);
    sb_free(&cmd);
    free(out);
    return rc;
}

static int cmd_check(const char *path) {
    const char *entry = path ? path : find_entry();
    if (!entry) { fprintf(stderr, "x: no src/main.x found in this directory\n"); return 1; }
    Node *prog = NULL;
    SemaResult r = analyze_entry(entry, &prog);
    if (r.ok) { printf("x: no errors\n"); return 0; }
    return 1;
}

static int cmd_emit_c(const char *path, const char *out_path) {
    const char *entry = path ? path : find_entry();
    if (!entry) { fprintf(stderr, "x: no src/main.x found in this directory\n"); return 1; }
    Node *prog = NULL;
    SemaResult r = analyze_entry(entry, &prog);
    if (!r.ok) return 1;
    char *c_code = codegen_generate(&r);
    if (out_path) write_file_or_die(out_path, c_code);
    else fputs(c_code, stdout);
    free(c_code);
    return 0;
}

static int cmd_clean(void) {
#if defined(_WIN32)
    if (x_system("rmdir /s /q build 2>NUL") < 0) { /* build/ may not exist; ignore */ }
#else
    if (x_system("rm -rf build") < 0) { /* build/ may not exist; ignore */ }
#endif
    printf("x: cleaned build/\n");
    return 0;
}

static const char *g_argv0 = "x";

static int cmd_test(void) {
    if (!is_dir("tests")) { fprintf(stderr, "x: no tests/ directory found\n"); return 1; }
    int total = 0, passed = 0;
    /* convention: tests directory holds *.x files, each with a fn main()
     * that "passes" simply by building and running to completion (this
     * draft's spec has no assertion/panic construct yet - see README). */
    StrBuf cmd; sb_init(&cmd);
#if defined(_WIN32)
    sb_append(&cmd, "dir /b tests\\*.x 2>NUL");
#else
    sb_append(&cmd, "ls tests/*.x 2>/dev/null");
#endif
    FILE *p = x_popen(cmd.data, "r");
    sb_free(&cmd);
    if (!p) { fprintf(stderr, "x: could not list tests/\n"); return 1; }
    char line[512];
    while (fgets(line, sizeof(line), p)) {
        size_t n = strlen(line);
        while (n > 0 && (line[n-1] == '\n' || line[n-1] == '\r')) line[--n] = '\0';
        if (n == 0) continue;
        char test_path[600];
#if defined(_WIN32)
        snprintf(test_path, sizeof(test_path), "tests\\%s", line);
#else
        snprintf(test_path, sizeof(test_path), "%s", line);
#endif
        const char *base = strrchr(line, '/');
#if defined(_WIN32)
        const char *bbase = strrchr(line, '\\');
        if (bbase && (!base || bbase > base)) base = bbase;
#endif
        base = base ? base + 1 : line;
        total++;
        printf("test %s ... ", test_path);
        fflush(stdout);
        Node *prog = NULL;
        SemaResult r = analyze_entry(test_path, &prog);
        if (!r.ok) { printf("FAIL (compile error)\n"); continue; }
        char *c_code = codegen_generate(&r);
        mkdir_p("build/tests");
        char c_path[700]; snprintf(c_path, sizeof(c_path), "build/tests/%s.c", base);
        write_file_or_die(c_path, c_code);
        free(c_code);
        TccInfo tcc = tcc_locate();
        char *runtime_dir = x_runtime_dir();
        char bin_path[700];
#if defined(_WIN32)
        snprintf(bin_path, sizeof(bin_path), "build/tests/%s.exe", base);
#else
        snprintf(bin_path, sizeof(bin_path), "build/tests/%s.bin", base);
#endif
        bool ok = tcc.found && tcc_compile(&tcc, c_path, bin_path, runtime_dir, &r.used_std_modules, false);
        free(runtime_dir);
        if (!ok) { printf("FAIL (build error)\n"); continue; }
        StrBuf run; sb_init(&run); sb_appendf(&run, "\"%s\"", bin_path);
        int rc = x_system(run.data);
        sb_free(&run);
        if (rc == 0) { printf("ok\n"); passed++; }
        else printf("FAIL (exited %d)\n", rc);
    }
    x_pclose(p);

    /* every .x under tests/errors must FAIL to compile with a message containing the text
     * given on the first line:  // error: some substring */
    if (is_dir("tests/errors")) {
        StrBuf lc; sb_init(&lc);
#if defined(_WIN32)
        sb_append(&lc, "dir /b tests\\errors\\*.x 2>NUL");
#else
        sb_append(&lc, "ls tests/errors/*.x 2>/dev/null");
#endif
        FILE *ep = x_popen(lc.data, "r");
        sb_free(&lc);
        char eline[512];
        while (ep && fgets(eline, sizeof(eline), ep)) {
            size_t n = strlen(eline);
            while (n > 0 && (eline[n-1] == '\n' || eline[n-1] == '\r')) eline[--n] = '\0';
            if (n == 0) continue;
            char path[700];
#if defined(_WIN32)
            snprintf(path, sizeof(path), "tests\\errors\\%s", eline);
#else
            snprintf(path, sizeof(path), "%s", eline);
#endif
            total++;
            printf("test %s ... ", path);
            fflush(stdout);
            char *src = read_file_or_die(path);
            char want[256] = "";
            if (src && strncmp(src, "// error: ", 10) == 0) {
                size_t k = 0;
                for (const char *c = src + 10; *c && *c != '\n' && *c != '\r' && k < sizeof(want) - 1; c++) want[k++] = *c;
                want[k] = '\0';
            }
            free(src);
            if (!want[0]) { printf("FAIL (missing '// error: ...' first line)\n"); continue; }
            StrBuf cc; sb_init(&cc);
            sb_appendf(&cc, "\"%s\" check \"%s\" 2>&1", g_argv0, path);
            FILE *cp = x_popen(cc.data, "r");
            sb_free(&cc);
            char out[8192]; size_t olen = 0;
            while (cp && olen < sizeof(out) - 1) { size_t r = fread(out + olen, 1, sizeof(out) - 1 - olen, cp); if (r == 0) break; olen += r; }
            out[olen] = '\0';
            int crc = cp ? x_pclose(cp) : -1;
            if (crc != 0 && strstr(out, want)) { printf("ok\n"); passed++; }
            else printf("FAIL (expected a compile error containing \"%s\")\n", want);
        }
        if (ep) x_pclose(ep);
    }
    printf("%d/%d tests passed\n", passed, total);
    return passed == total ? 0 : 1;
}

static int cmd_get(const char *url) {
    mkdir_p("expansion");
    const char *slash = strrchr(url, '/');
    const char *name = slash ? slash + 1 : url;
    char dest[512];
    snprintf(dest, sizeof(dest), "expansion/%s", name);
    StrBuf cmd; sb_init(&cmd);
    sb_appendf(&cmd, "git clone --depth 1 \"%s\" \"%s\"", url, dest);
    int rc = x_system(cmd.data);
    sb_free(&cmd);
    if (rc != 0) { fprintf(stderr, "x: failed to fetch '%s'\n", url); return 1; }
    printf("x: fetched '%s' into %s\n", url, dest);
    return 0;
}

static int cmd_remove(const char *name) {
    char dest[512];
    snprintf(dest, sizeof(dest), "expansion/%s", name);
    if (!file_exists(dest)) { fprintf(stderr, "x: no extension named '%s'\n", name); return 1; }
    StrBuf cmd; sb_init(&cmd);
#if defined(_WIN32)
    sb_appendf(&cmd, "rmdir /s /q \"%s\"", dest);
#else
    sb_appendf(&cmd, "rm -rf \"%s\"", dest);
#endif
    if (x_system(cmd.data) < 0) { fprintf(stderr, "x: failed to remove '%s'\n", name); }
    sb_free(&cmd);
    printf("x: removed '%s'\n", name);
    return 0;
}

static int cmd_list(void) {
    if (!is_dir("expansion")) { printf("(no extensions)\n"); return 0; }
    StrBuf cmd; sb_init(&cmd);
#if defined(_WIN32)
    sb_append(&cmd, "dir /b expansion");
#else
    sb_append(&cmd, "ls expansion");
#endif
    if (x_system(cmd.data) < 0) { fprintf(stderr, "x: failed to list extensions\n"); }
    sb_free(&cmd);
    return 0;
}


/* ---------------- x std ---------------- */
#include "builtins.h"

static void print_std_module_to(FILE *out, const char *short_name) {
    char dotted[64]; snprintf(dotted, sizeof(dotted), "std.%s", short_name);
    Symbol *m = builtins_lookup_std_module(dotted);
    if (!m || !m->module_scope) { fprintf(out, "std/%s\n", short_name); return; }
    fprintf(out, "std/%s\n", short_name);
    int n = 0;
    for (size_t i = 0; i < m->module_scope->symbols.len; i++) {
        Symbol *f = m->module_scope->symbols.items[i];
        if (f->kind != SYM_FN) continue;
        StrBuf sb; sb_init(&sb);
        sb_appendf(&sb, "  %s::%s(", short_name, f->name);
        for (size_t p = 0; p < f->param_types.len; p++) {
            if (p) sb_append(&sb, ", ");
            sb_append(&sb, type_display(f->param_types.items[p]));
        }
        sb_append(&sb, ")");
        if (f->ret_type) sb_appendf(&sb, " %s", type_display(f->ret_type));
        fprintf(out, "%s\n", sb.data);
        sb_free(&sb);
        n++;
    }
    if (n == 0) fprintf(out, "  (generic module: signatures depend on the element type, e.g. push/get/set/len)\n");
    if (strcmp(short_name, "sync") == 0) {
        fprintf(out, "  sync::chan(int) chan<T>\n  sync::send(chan<T>, T) void\n  sync::recv(chan<T>) T\n"
               "  sync::close(chan<T>) void\n  sync::drained(chan<T>) bool\n  sync::wait(chan<T>) bool\n  (and the statement `spawn f(args)`, which yields an int thread id)\n");
    }
}
static void print_std_module(const char *short_name) { print_std_module_to(stdout, short_name); }


static int cmd_std(const char *module) {
    type_system_init();
    if (module && strcmp(module, "install") == 0) {
        /* refresh expansion/std in the current project (e.g. one made by an older x) */
        int n = install_std(".");
        printf("x: installed %d standard library modules into expansion/std/\n", n);
        return 0;
    }
    if (module) {
        const char *name = strncmp(module, "std/", 4) == 0 ? module + 4 : module;
        for (int i = 0; BUILTIN_STD_MODULE_NAMES[i]; i++)
            if (strcmp(BUILTIN_STD_MODULE_NAMES[i], name) == 0) { print_std_module(name); return 0; }
        fprintf(stderr, "x: unknown standard module '%s'\n", module);
        return 1;
    }
    for (int i = 0; BUILTIN_STD_MODULE_NAMES[i]; i++) print_std_module(BUILTIN_STD_MODULE_NAMES[i]);
    return 0;
}

static void print_help(void) {
    printf(
        "x - the X language toolchain (%s)\n\n"
        "USAGE:\n"
        "  x new <name>        create a new project (alias: x init)\n"
        "  x std [module]      list the standard library and its signatures\n"
        "  x std install       (re)copy the standard library into expansion/std/\n"
        "  x get <url>         fetch an extension into expansion/\n"
        "  x remove <name>     remove an extension\n"
        "  x list              list installed extensions\n"
        "  x build [--release|--debug]   build the project (build/<name>)\n"
        "  x run [-- args...]  build and run the project\n"
        "  x check [file]      type-check only, no output binary\n"
        "  x emit-c [file] [-o out.c]   print/write the generated C\n"
        "  x fmt [file]        reformat X source\n"
        "  x test              build and run tests/*.x\n"
        "  x clean             remove build/\n"
        "  x version           print the compiler version\n"
        "  x help              show this message\n",
        X_VERSION);
}

/* ---------------- x fmt: a small AST-driven pretty-printer ---------------- */
#include "fmt.h"

/* ---------------- x repl ---------------- */

static bool looks_like_top_level_decl(const char *line) {
    const char *kws[] = {"fn ", "struct ", "interface ", "trait ", "enum ", "use ", NULL};
    for (int i = 0; kws[i]; i++) if (strncmp(line, kws[i], strlen(kws[i])) == 0) return true;
    return false;
}

static int cmd_repl(void) {
    printf("x repl (%s) - type X statements/declarations, Ctrl+D to exit\n", X_VERSION);
    StrBuf top; sb_init(&top);       /* accumulated struct/fn/etc declarations */
    StrBuf body; sb_init(&body);     /* accumulated statements inside an implicit main() */
    sb_append(&top, "const io = @import(\"std/io\")\n");

    char line[4096];
    mkdir_p("build/repl");
    for (;;) {
        printf(">> ");
        fflush(stdout);
        if (!fgets(line, sizeof(line), stdin)) { printf("\n"); break; }
        size_t n = strlen(line);
        while (n > 0 && (line[n-1] == '\n' || line[n-1] == '\r')) line[--n] = '\0';
        if (n == 0) continue;

        StrBuf trial_top; sb_init(&trial_top); sb_append(&trial_top, top.data);
        StrBuf trial_body; sb_init(&trial_body); sb_append(&trial_body, body.data);
        if (looks_like_top_level_decl(line)) { sb_append(&trial_top, line); sb_append_char(&trial_top, '\n'); }
        else { sb_append(&trial_body, "  "); sb_append(&trial_body, line); sb_append_char(&trial_body, '\n'); }

        StrBuf full; sb_init(&full);
        sb_append(&full, trial_top.data);
        sb_append(&full, "\nfn main() {\n");
        sb_append(&full, trial_body.data);
        sb_append(&full, "}\n");

        write_file_or_die("build/repl/_repl.x", full.data);
        sb_free(&full);

        Node *prog = NULL;
        SemaResult r = analyze_entry("build/repl/_repl.x", &prog);
        if (!r.ok) { sb_free(&trial_top); sb_free(&trial_body); continue; } /* diagnostics already printed */

        char *c_code = codegen_generate(&r);
        write_file_or_die("build/repl/_repl_gen.c", c_code);
        free(c_code);

        TccInfo tcc = tcc_locate();
        char *runtime_dir = x_runtime_dir();
#if defined(_WIN32)
        const char *bin = "build/repl/_repl.exe";
#else
        const char *bin = "build/repl/_repl.bin";
#endif
        bool ok = tcc.found && tcc_compile(&tcc, "build/repl/_repl_gen.c", bin, runtime_dir, &r.used_std_modules, false);
        free(runtime_dir);
        if (!ok) { sb_free(&trial_top); sb_free(&trial_body); continue; }

        sb_free(&top); top = trial_top;
        sb_free(&body); body = trial_body;

        StrBuf run; sb_init(&run);
#if defined(_WIN32)
        sb_appendf(&run, "\"%s\"", bin);
#else
        sb_appendf(&run, "'%s'", bin);
#endif
        if (x_system(run.data) < 0) { fprintf(stderr, "x: failed to run\n"); }
        sb_free(&run);
    }
    sb_free(&top); sb_free(&body);
    return 0;
}

int main(int argc, char **argv) {
    g_argv0 = argv[0];
    if (argc < 2) { print_help(); return 1; }
    const char *cmd = argv[1];

    if (strcmp(cmd, "version") == 0 || strcmp(cmd, "--version") == 0) { printf("x %s\n", X_VERSION); return 0; }
    if (strcmp(cmd, "help") == 0 || strcmp(cmd, "--help") == 0) { print_help(); return 0; }
    if (strcmp(cmd, "std") == 0) return cmd_std(argc > 2 ? argv[2] : NULL);
    if (strcmp(cmd, "init") == 0 || strcmp(cmd, "new") == 0) {
        if (argc < 3) { fprintf(stderr, "usage: x init <name>\n"); return 1; }
        return cmd_init(argv[2]);
    }
    if (strcmp(cmd, "build") == 0) {
        bool release = false;
        for (int i = 2; i < argc; i++) if (strcmp(argv[i], "--release") == 0) release = true;
        return cmd_build(release);
    }
    if (strcmp(cmd, "run") == 0) {
        int pass_argc = 0; char **pass_argv = NULL;
        for (int i = 2; i < argc; i++) if (strcmp(argv[i], "--") == 0) { pass_argc = argc - i - 1; pass_argv = argv + i + 1; break; }
        return cmd_run(pass_argc, pass_argv);
    }
    if (strcmp(cmd, "check") == 0) return cmd_check(argc > 2 ? argv[2] : NULL);
    if (strcmp(cmd, "emit-c") == 0) {
        const char *file = NULL, *out = NULL;
        for (int i = 2; i < argc; i++) {
            if (strcmp(argv[i], "-o") == 0 && i + 1 < argc) out = argv[++i];
            else file = argv[i];
        }
        return cmd_emit_c(file, out);
    }
    if (strcmp(cmd, "clean") == 0) return cmd_clean();
    if (strcmp(cmd, "test") == 0) return cmd_test();
    if (strcmp(cmd, "get") == 0) {
        if (argc < 3) { fprintf(stderr, "usage: x get <url>\n"); return 1; }
        return cmd_get(argv[2]);
    }
    if (strcmp(cmd, "remove") == 0) {
        if (argc < 3) { fprintf(stderr, "usage: x remove <name>\n"); return 1; }
        return cmd_remove(argv[2]);
    }
    if (strcmp(cmd, "list") == 0) return cmd_list();
    if (strcmp(cmd, "fmt") == 0) return cmd_fmt(argc > 2 ? argv[2] : NULL);
    if (strcmp(cmd, "repl") == 0) return cmd_repl();

    fprintf(stderr, "x: unknown command '%s'\n\n", cmd);
    print_help();
    return 1;
}
