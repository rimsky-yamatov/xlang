#ifndef X_STD_RANDOM_H
#define X_STD_RANDOM_H
#include <stdint.h>

int64_t xstd_random_int(int64_t min, int64_t max); /* inclusive range */
double xstd_random_float(void);                     /* [0, 1) */
void xstd_random_seed(int64_t s);

#endif
