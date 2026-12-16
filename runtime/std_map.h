#ifndef X_STD_MAP_H
#define X_STD_MAP_H
#include "xruntime.h"
#include <stdint.h>

x_map *xstd_map_new(void);
int64_t xstd_map_len(x_map *m);
bool xstd_map_has(x_map *m, const char *key);

void xstd_map_set_i(x_map *m, const char *key, int64_t v);
void xstd_map_set_f(x_map *m, const char *key, double v);
void xstd_map_set_p(x_map *m, const char *key, void *v);

int64_t xstd_map_get_i(x_map *m, const char *key);
double  xstd_map_get_f(x_map *m, const char *key);
void   *xstd_map_get_p(x_map *m, const char *key);

#endif
