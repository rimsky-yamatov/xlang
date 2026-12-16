#ifndef X_STD_ZIP_H
#define X_STD_ZIP_H
#include "xruntime.h"

/* Raw zlib compress/decompress of an in-memory string (zlib-wrapped
 * deflate stream, not a .zip container). */
x_string xstd_zip_compress(x_string data);
x_string xstd_zip_decompress(x_string data);

/* Real, minimal .zip container support (openable by any standard zip
 * tool). pack() writes a single file into a new .zip (stored, no
 * compression - kept simple and robust). unpack() extracts every entry
 * of an existing .zip (stored or deflated) into dest_dir. */
bool xstd_zip_pack(x_string filepath, x_string out_zip_path);
bool xstd_zip_unpack(x_string zip_path, x_string dest_dir);

#endif
