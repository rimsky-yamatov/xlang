#ifndef X_STD_OS_H
#define X_STD_OS_H
#include "xruntime.h"
#include <stdint.h>

x_array *xstd_os_args(void);
x_string xstd_os_env(x_string name);
void xstd_os_exit(int64_t code);
x_string xstd_os_platform(void);

#endif
