#include "std_test.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void fail(x_string message) {
    fprintf(stderr, "assertion failed: %.*s\n", (int)message.len, message.data);
}

void xstd_test_assert(bool cond, x_string message) {
    if (!cond) { fail(message); exit(1); }
}

void xstd_test_eq_int(int64_t actual, int64_t expected, x_string message) {
    if (actual != expected) {
        fail(message);
        fprintf(stderr, "  expected %lld, got %lld\n", (long long)expected, (long long)actual);
        exit(1);
    }
}

void xstd_test_eq_str(x_string actual, x_string expected, x_string message) {
    if (actual.len != expected.len || memcmp(actual.data, expected.data, (size_t)actual.len) != 0) {
        fail(message);
        fprintf(stderr, "  expected \"%.*s\", got \"%.*s\"\n",
                (int)expected.len, expected.data, (int)actual.len, actual.data);
        exit(1);
    }
}
