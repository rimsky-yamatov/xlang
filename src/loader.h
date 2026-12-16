/* loader.h - reads the entry .x file and recursively follows any local
 * file imports (`@import("./math.x")`, `@import("file.x")`), parsing
 * each exactly once and splicing every file's top-level items into a
 * single merged ND_PROGRAM for whole-program analysis (see sema.h).
 * std.* and @c(...) imports are left untouched here; sema.c resolves
 * those directly. */
#ifndef X_LOADER_H
#define X_LOADER_H

#include "ast.h"
#include <stdbool.h>

/* Returns NULL on failure (e.g. entry file not found; diag_error() has
 * already recorded why). */
Node *load_program(const char *entry_path);

#endif /* X_LOADER_H */
