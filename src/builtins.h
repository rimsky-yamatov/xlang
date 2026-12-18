/* builtins.h - registers the compile-time signatures of the X standard
 * library (everything reachable via @import("std/<module>")) so sema.c can type
 * check calls into it. The actual C implementations live under runtime/.
 *
 * std.array, std.map, and (for println/print/eprintln) std.io are
 * generic over element/value type and are special-cased directly in
 * sema.c / codegen.c instead of going through this table - see the
 * `is_array_module` / `is_map_module` checks there.
 */
#ifndef X_BUILTINS_H
#define X_BUILTINS_H

#include "sema.h"

/* Returns a SYM_MODULE for a "std.xxx" dotted import name, or NULL if
 * `dotted_name` isn't a known standard module. `used_std_modules` (from
 * SemaResult) should be updated by the caller when this succeeds. */
Symbol *builtins_lookup_std_module(const char *dotted_name);

/* All recognized "std.xxx" module short-names (io, array, map, ...),
 * NULL-terminated, for diagnostics / `x list` type surfaces. */
extern const char *BUILTIN_STD_MODULE_NAMES[];

#endif /* X_BUILTINS_H */
