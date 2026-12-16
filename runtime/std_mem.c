#include "std_mem.h"
#include <stdlib.h>

uint8_t *xstd_mem_alloc(int64_t size) { return (uint8_t *)xrt_alloc((size_t)(size < 0 ? 0 : size)); }
void xstd_mem_free(void *p) { free(p); }
