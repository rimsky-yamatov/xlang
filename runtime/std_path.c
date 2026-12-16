#if !defined(_WIN32)
#define _DEFAULT_SOURCE
#define _XOPEN_SOURCE 700
#endif

#include "std_path.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

#if defined(_WIN32)
#define X_PATH_SEP '\\'
#include <windows.h>
#else
#define X_PATH_SEP '/'
#include <limits.h>
#include <stdlib.h>
#ifndef PATH_MAX
#define PATH_MAX 4096
#endif
#endif

static bool is_sep(char c) { return c == '/' || c == '\\'; }

x_string xstd_path_join(x_string a, x_string b) {
    if (a.len == 0) return xstr_from_bytes(b.data, b.len);
    if (b.len == 0) return xstr_from_bytes(a.data, a.len);
    bool need_sep = !is_sep(a.data[a.len - 1]);
    int64_t total = a.len + (need_sep ? 1 : 0) + b.len;
    char *buf = xrt_alloc((size_t)total + 1);
    memcpy(buf, a.data, (size_t)a.len);
    int64_t pos = a.len;
    if (need_sep) buf[pos++] = X_PATH_SEP;
    memcpy(buf + pos, b.data, (size_t)b.len);
    buf[total] = '\0';
    x_string r; r.data = buf; r.len = total;
    return r;
}

x_string xstd_path_basename(x_string p) {
    int64_t i = p.len;
    while (i > 0 && !is_sep(p.data[i - 1])) i--;
    return xstr_from_bytes(p.data + i, p.len - i);
}

x_string xstd_path_dirname(x_string p) {
    int64_t i = p.len;
    while (i > 0 && !is_sep(p.data[i - 1])) i--;
    while (i > 0 && is_sep(p.data[i - 1])) i--;
    if (i == 0) return xstr_from_cstr(".");
    return xstr_from_bytes(p.data, i);
}

x_string xstd_path_ext(x_string p) {
    int64_t i = p.len;
    while (i > 0 && p.data[i - 1] != '.' && !is_sep(p.data[i - 1])) i--;
    if (i == 0 || is_sep(p.data[i - 1])) return xstr_from_cstr("");
    return xstr_from_bytes(p.data + i - 1, p.len - (i - 1));
}

x_string xstd_path_abs(x_string p) {
#if defined(_WIN32)
    char buf[MAX_PATH];
    DWORD n = GetFullPathNameA(xstr_to_cstr(p), MAX_PATH, buf, NULL);
    if (n == 0) return xstr_from_bytes(p.data, p.len);
    return xstr_from_bytes(buf, (int64_t)n);
#else
    char buf[PATH_MAX];
    if (realpath(xstr_to_cstr(p), buf) == NULL) return xstr_from_bytes(p.data, p.len);
    return xstr_from_cstr(buf);
#endif
}
