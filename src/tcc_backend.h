/* tcc_backend.h - finds (or installs) a usable `tcc`, and drives it to
 * turn generated C + the X runtime into a native executable. */
#ifndef X_TCC_BACKEND_H
#define X_TCC_BACKEND_H

#include "util.h"
#include <stdbool.h>

typedef struct {
    bool found;
    char *exe_path;   /* path to the tcc executable to invoke */
    char *root_dir;   /* install root, for -B<root_dir> (NULL if system tcc) */
} TccInfo;

/* Finds the TinyCC bundled with X (built from the third_party/tinycc
 * submodule into toolchain/tcc). $X_TCC overrides it. */
TccInfo tcc_locate(void);

/* The runtime C file behind a std module (e.g. "io" -> "std_io.c"), or NULL. */
const char *std_module_c_file(const char *mod);

/* Compiles `c_file` into `output_binary`, linking the X runtime sources
 * plus any extra system libraries implied by `used_std_modules` (e.g.
 * "http" -> -lcurl). `runtime_dir` must contain xruntime.h and the other
 * std_*.h/.c files. Returns true on success. For emitting generated C
 * without invoking tcc at all (`x emit-c`), see codegen_generate() -
 * that path never touches this file.
 */
bool tcc_compile(const TccInfo *tcc, const char *c_file, const char *output_binary,
                  const char *runtime_dir, PtrVec *used_std_modules, bool release_mode);

/* Directory used for X's own state: an auto-built tcc, cached downloads,
 * etc. Honors $X_HOME, else "<home>/.xlang". Caller owns the string. */
char *x_home_dir(void);

/* Locates the directory containing xruntime.h and friends: $X_RUNTIME_DIR,
 * else relative to the running executable, else a build-time default. */
char *x_runtime_dir(void);

#endif /* X_TCC_BACKEND_H */
