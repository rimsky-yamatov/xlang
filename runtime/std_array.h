#ifndef X_STD_ARRAY_H
#define X_STD_ARRAY_H
#include "xruntime.h"
#include <stdint.h>

x_array *xstd_array_new(void);
int64_t xstd_array_len(x_array *a);

void xstd_array_push_i(x_array *a, int64_t v);
void xstd_array_push_f(x_array *a, double v);
void xstd_array_push_p(x_array *a, void *v);

int64_t xstd_array_get_i(x_array *a, int64_t idx);
double  xstd_array_get_f(x_array *a, int64_t idx);
void   *xstd_array_get_p(x_array *a, int64_t idx);

void xstd_array_set_i(x_array *a, int64_t idx, int64_t v);
void xstd_array_set_f(x_array *a, int64_t idx, double v);
void xstd_array_set_p(x_array *a, int64_t idx, void *v);

int64_t xstd_array_pop_i(x_array *a);
double  xstd_array_pop_f(x_array *a);
void   *xstd_array_pop_p(x_array *a);

void xstd_array_sort_i(x_array *a); /* ascending */
void xstd_array_sort_f(x_array *a); /* ascending */

#endif
