#ifndef X_STD_MEM_H
#define X_STD_MEM_H
#include "xruntime.h"
#include <stdint.h>

uint8_t *xstd_mem_alloc(int64_t size);
void xstd_mem_free(void *p);

#endif
