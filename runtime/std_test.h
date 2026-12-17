#ifndef X_STD_TEST_H
#define X_STD_TEST_H
#include "xruntime.h"
#include <stdint.h>

/* Assertions for tests/*.x. A failed check prints a message to stderr and
 * exits with status 1, which `x test` reports as FAIL. */
void xstd_test_assert(bool cond, x_string message);
void xstd_test_eq_int(int64_t actual, int64_t expected, x_string message);
void xstd_test_eq_str(x_string actual, x_string expected, x_string message);

#endif
