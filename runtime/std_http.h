#ifndef X_STD_HTTP_H
#define X_STD_HTTP_H
#include "xruntime.h"

/* Backed by libcurl. Returns an empty string on failure (network error,
 * non-2xx status, etc). This is a v0 convenience API: it does not expose
 * headers, status codes, or streaming - see README for the roadmap. */
x_string xstd_http_get(x_string url);
x_string xstd_http_post(x_string url, x_string body);
bool xstd_http_download(x_string url, x_string dest_path);

#endif
