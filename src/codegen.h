/* codegen.h - lowers a checked SemaResult into a single C translation unit. */
#ifndef X_CODEGEN_H
#define X_CODEGEN_H

#include "sema.h"

/* Generates the full C source text for the program. Caller owns the
 * returned buffer (free() it). Only call this after sema_analyze()
 * reports ok=true - codegen assumes a fully type-checked, error-free
 * program and does not re-validate. */
char *codegen_generate(SemaResult *sema);

#endif /* X_CODEGEN_H */
