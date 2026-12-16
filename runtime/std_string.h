#ifndef X_STD_STRING_H
#define X_STD_STRING_H
#include "xruntime.h"
#include <stdint.h>

int64_t xstd_string_len(x_string s);
x_string xstd_string_upper(x_string s);
x_string xstd_string_lower(x_string s);
x_string xstd_string_trim(x_string s);
bool xstd_string_contains(x_string s, x_string needle);
bool xstd_string_starts_with(x_string s, x_string prefix);
bool xstd_string_ends_with(x_string s, x_string suffix);
x_array *xstd_string_split(x_string s, x_string sep);
x_string xstd_string_substring(x_string s, int64_t start, int64_t end);
x_string xstd_string_concat(x_string a, x_string b);
int64_t xstd_string_index_of(x_string s, x_string needle);
x_string xstd_string_replace(x_string s, x_string from, x_string to);
int64_t xstd_string_to_int(x_string s);
double xstd_string_to_float(x_string s);
x_string xstd_string_from_int(int64_t v);
x_string xstd_string_from_float(double v);
bool xstd_string_eq(x_string a, x_string b);

#endif
