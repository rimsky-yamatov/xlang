#ifndef X_STD_PATH_H
#define X_STD_PATH_H
#include "xruntime.h"

x_string xstd_path_join(x_string a, x_string b);
x_string xstd_path_basename(x_string p);
x_string xstd_path_dirname(x_string p);
x_string xstd_path_ext(x_string p);
x_string xstd_path_abs(x_string p);

#endif
