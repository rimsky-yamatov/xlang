#include "std_random.h"
#include <stdlib.h>
#include <time.h>
#include <stdbool.h>

static bool g_seeded = false;

static void ensure_seeded(void) {
    if (!g_seeded) { srand((unsigned)time(NULL)); g_seeded = true; }
}

int64_t xstd_random_int(int64_t min, int64_t max) {
    ensure_seeded();
    if (max <= min) return min;
    uint64_t range = (uint64_t)(max - min) + 1;
    return min + (int64_t)((uint64_t)rand() % range);
}

double xstd_random_float(void) {
    ensure_seeded();
    return (double)rand() / ((double)RAND_MAX + 1.0);
}

void xstd_random_seed(int64_t s) { srand((unsigned)s); g_seeded = true; }
