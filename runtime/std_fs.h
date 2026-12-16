#ifndef X_STD_FS_H
#define X_STD_FS_H
#include "xruntime.h"
#include <stdint.h>

bool xstd_fs_exists(x_string path);
x_string xstd_fs_read(x_string path);
bool xstd_fs_write(x_string path, x_string content);
bool xstd_fs_append(x_string path, x_string content);
bool xstd_fs_remove(x_string path);
bool xstd_fs_mkdir(x_string path);
bool xstd_fs_is_dir(x_string path);
x_array *xstd_fs_list_dir(x_string path);

#endif
