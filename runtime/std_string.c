#include "std_string.h"
#include "std_array.h"
#include <string.h>
#include <ctype.h>
#include <stdlib.h>
#include <stdio.h>

int64_t xstd_string_len(x_string s) { return s.len; }

x_string xstd_string_upper(x_string s) {
    x_string r = xstr_from_bytes(s.data, s.len);
    for (int64_t i = 0; i < r.len; i++) r.data[i] = (char)toupper((unsigned char)r.data[i]);
    return r;
}
x_string xstd_string_lower(x_string s) {
    x_string r = xstr_from_bytes(s.data, s.len);
    for (int64_t i = 0; i < r.len; i++) r.data[i] = (char)tolower((unsigned char)r.data[i]);
    return r;
}
x_string xstd_string_trim(x_string s) {
    int64_t start = 0, end = s.len;
    while (start < end && isspace((unsigned char)s.data[start])) start++;
    while (end > start && isspace((unsigned char)s.data[end - 1])) end--;
    return xstr_from_bytes(s.data + start, end - start);
}

static int64_t find_sub(x_string s, x_string needle, int64_t from) {
    if (needle.len == 0) return from <= s.len ? from : -1;
    for (int64_t i = from; i + needle.len <= s.len; i++) {
        if (memcmp(s.data + i, needle.data, (size_t)needle.len) == 0) return i;
    }
    return -1;
}

bool xstd_string_contains(x_string s, x_string needle) { return find_sub(s, needle, 0) >= 0; }
bool xstd_string_starts_with(x_string s, x_string prefix) {
    if (prefix.len > s.len) return false;
    return memcmp(s.data, prefix.data, (size_t)prefix.len) == 0;
}
bool xstd_string_ends_with(x_string s, x_string suffix) {
    if (suffix.len > s.len) return false;
    return memcmp(s.data + (s.len - suffix.len), suffix.data, (size_t)suffix.len) == 0;
}

x_array *xstd_string_split(x_string s, x_string sep) {
    x_array *out = xstd_array_new();
    if (sep.len == 0) {
        for (int64_t i = 0; i < s.len; i++) {
            x_string piece = xstr_from_bytes(s.data + i, 1);
            xstd_array_push_p(out, xstd_box_string(piece));
            free(piece.data);
        }
        return out;
    }
    int64_t start = 0;
    for (;;) {
        int64_t idx = find_sub(s, sep, start);
        if (idx < 0) {
            x_string piece = xstr_from_bytes(s.data + start, s.len - start);
            xstd_array_push_p(out, xstd_box_string(piece));
            free(piece.data);
            break;
        }
        x_string piece = xstr_from_bytes(s.data + start, idx - start);
        xstd_array_push_p(out, xstd_box_string(piece));
        free(piece.data);
        start = idx + sep.len;
    }
    return out;
}

x_string xstd_string_substring(x_string s, int64_t start, int64_t end) {
    if (start < 0) start = 0;
    if (end > s.len) end = s.len;
    if (start >= end) return xstr_from_bytes("", 0);
    return xstr_from_bytes(s.data + start, end - start);
}

x_string xstd_string_concat(x_string a, x_string b) {
    char *buf = xrt_alloc((size_t)(a.len + b.len) + 1);
    if (a.len) memcpy(buf, a.data, (size_t)a.len);
    if (b.len) memcpy(buf + a.len, b.data, (size_t)b.len);
    buf[a.len + b.len] = '\0';
    x_string r; r.data = buf; r.len = a.len + b.len;
    return r;
}

int64_t xstd_string_index_of(x_string s, x_string needle) { return find_sub(s, needle, 0); }

x_string xstd_string_replace(x_string s, x_string from, x_string to) {
    if (from.len == 0) return xstr_from_bytes(s.data, s.len);
    size_t cap = (size_t)s.len + 16;
    char *buf = xrt_alloc(cap);
    size_t out_len = 0;
    int64_t i = 0;
    while (i < s.len) {
        int64_t idx = find_sub(s, from, i);
        int64_t chunk_end = idx < 0 ? s.len : idx;
        size_t chunk_len = (size_t)(chunk_end - i);
        while (out_len + chunk_len + (size_t)to.len + 1 > cap) { cap *= 2; buf = xrt_realloc(buf, cap); }
        memcpy(buf + out_len, s.data + i, chunk_len);
        out_len += chunk_len;
        if (idx < 0) break;
        memcpy(buf + out_len, to.data, (size_t)to.len);
        out_len += (size_t)to.len;
        i = idx + from.len;
    }
    buf[out_len] = '\0';
    x_string r; r.data = buf; r.len = (int64_t)out_len;
    return r;
}

int64_t xstd_string_to_int(x_string s) { return (int64_t)strtoll(s.data, NULL, 10); }
double xstd_string_to_float(x_string s) { return strtod(s.data, NULL); }
x_string xstd_string_from_int(int64_t v) {
    char buf[32];
    snprintf(buf, sizeof(buf), "%lld", (long long)v);
    return xstr_from_cstr(buf);
}
x_string xstd_string_from_float(double v) {
    char buf[64];
    snprintf(buf, sizeof(buf), "%.10g", v);
    return xstr_from_cstr(buf);
}

bool xstd_string_eq(x_string a, x_string b) {
    if (a.len != b.len) return false;
    if (a.len == 0) return true;
    return memcmp(a.data, b.data, (size_t)a.len) == 0;
}
