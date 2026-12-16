#include "std_io.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void xstd_io_println_str(x_string s) { fwrite(s.data, 1, (size_t)s.len, stdout); fputc('\n', stdout); }
void xstd_io_println_int(int64_t v) { printf("%lld\n", (long long)v); }
void xstd_io_println_float(double v) { printf("%.10g\n", v); }
void xstd_io_println_bool(bool v) { printf("%s\n", v ? "true" : "false"); }
void xstd_io_println_char(uint8_t v) { putchar(v); putchar('\n'); }

void xstd_io_print_str(x_string s) { fwrite(s.data, 1, (size_t)s.len, stdout); }
void xstd_io_print_int(int64_t v) { printf("%lld", (long long)v); }
void xstd_io_print_float(double v) { printf("%.10g", v); }
void xstd_io_print_bool(bool v) { printf("%s", v ? "true" : "false"); }
void xstd_io_print_char(uint8_t v) { putchar(v); }

void xstd_io_eprintln_str(x_string s) { fwrite(s.data, 1, (size_t)s.len, stderr); fputc('\n', stderr); }
void xstd_io_eprintln_int(int64_t v) { fprintf(stderr, "%lld\n", (long long)v); }
void xstd_io_eprintln_float(double v) { fprintf(stderr, "%.10g\n", v); }
void xstd_io_eprintln_bool(bool v) { fprintf(stderr, "%s\n", v ? "true" : "false"); }
void xstd_io_eprintln_char(uint8_t v) { fputc(v, stderr); fputc('\n', stderr); }

x_string xstd_io_read_line(void) {
    size_t cap = 128, len = 0;
    char *buf = xrt_alloc(cap);
    int c;
    bool got_any = false;
    while ((c = fgetc(stdin)) != EOF) {
        got_any = true;
        if (c == '\n') break;
        if (len + 1 >= cap) { cap *= 2; buf = xrt_realloc(buf, cap); }
        buf[len++] = (char)c;
    }
    if (len > 0 && buf[len - 1] == '\r') len--;
    if (!got_any) { free(buf); x_string e; e.data = ""; e.len = 0; return e; }
    x_string r = xstr_from_bytes(buf, (int64_t)len);
    free(buf);
    return r;
}
