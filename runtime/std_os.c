#include "std_os.h"
#include "std_array.h"
#include <stdlib.h>
#include <string.h>

x_array *xstd_os_args(void) {
    x_array *out = xstd_array_new();
    int argc = xrt_argc();
    char **argv = xrt_argv();
    for (int i = 0; i < argc; i++) xstd_array_push_p(out, xstd_box_string(xstr_from_cstr(argv[i])));
    return out;
}

x_string xstd_os_env(x_string name) {
    char *tmp = xstr_to_cstr(name); /* already NUL-terminated */
    const char *v = getenv(tmp);
    return v ? xstr_from_cstr(v) : xstr_from_cstr("");
}

void xstd_os_exit(int64_t code) { exit((int)code); }

x_string xstd_os_platform(void) {
#if defined(_WIN32)
    return xstr_from_cstr("windows");
#elif defined(__APPLE__)
    return xstr_from_cstr("macos");
#elif defined(__linux__)
    return xstr_from_cstr("linux");
#else
    return xstr_from_cstr("unknown");
#endif
}
