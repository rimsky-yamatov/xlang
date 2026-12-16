#ifndef X_STD_IO_H
#define X_STD_IO_H
#include "xruntime.h"
#include <stdint.h>

void xstd_io_println_str(x_string s);
void xstd_io_println_int(int64_t v);
void xstd_io_println_float(double v);
void xstd_io_println_bool(bool v);
void xstd_io_println_char(uint8_t v);

void xstd_io_print_str(x_string s);
void xstd_io_print_int(int64_t v);
void xstd_io_print_float(double v);
void xstd_io_print_bool(bool v);
void xstd_io_print_char(uint8_t v);

void xstd_io_eprintln_str(x_string s);
void xstd_io_eprintln_int(int64_t v);
void xstd_io_eprintln_float(double v);
void xstd_io_eprintln_bool(bool v);
void xstd_io_eprintln_char(uint8_t v);

x_string xstd_io_read_line(void);

#endif
