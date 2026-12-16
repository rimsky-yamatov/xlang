#ifndef X_STD_SQLITE3_H
#define X_STD_SQLITE3_H
#include "xruntime.h"
#include <stdint.h>

/* Handle is an opaque pointer (sqlite3*, reinterpreted as uint8_t* so it
 * fits X's existing pointer type story without introducing a new X
 * builtin type). v0 scope: open/close/exec plus single-scalar queries;
 * full row iteration is a documented follow-up (see README). */
uint8_t *xstd_sqlite3_open(x_string path);
void xstd_sqlite3_close(uint8_t *handle);
bool xstd_sqlite3_exec(uint8_t *handle, x_string sql);
int64_t xstd_sqlite3_query_int(uint8_t *handle, x_string sql);
x_string xstd_sqlite3_query_string(uint8_t *handle, x_string sql);

#endif
