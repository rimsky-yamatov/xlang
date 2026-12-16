#include "std_http.h"
#include <curl/curl.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

typedef struct { char *data; size_t len; size_t cap; } Buf;
static void buf_init(Buf *b) { b->cap = 4096; b->len = 0; b->data = xrt_alloc(b->cap); }
static size_t write_cb(void *ptr, size_t size, size_t nmemb, void *userdata) {
    Buf *b = (Buf *)userdata;
    size_t n = size * nmemb;
    if (b->len + n + 1 > b->cap) {
        while (b->len + n + 1 > b->cap) b->cap *= 2;
        b->data = xrt_realloc(b->data, b->cap);
    }
    memcpy(b->data + b->len, ptr, n);
    b->len += n;
    b->data[b->len] = '\0';
    return n;
}

static bool g_curl_inited = false;
static void ensure_curl(void) {
    if (!g_curl_inited) { curl_global_init(CURL_GLOBAL_DEFAULT); g_curl_inited = true; }
}

x_string xstd_http_get(x_string url) {
    ensure_curl();
    CURL *c = curl_easy_init();
    if (!c) return xstr_from_cstr("");
    Buf buf; buf_init(&buf);
    curl_easy_setopt(c, CURLOPT_URL, xstr_to_cstr(url));
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, write_cb);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, &buf);
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(c, CURLOPT_TIMEOUT, 30L);
    curl_easy_setopt(c, CURLOPT_USERAGENT, "x-lang/0.1");
    CURLcode res = curl_easy_perform(c);
    curl_easy_cleanup(c);
    if (res != CURLE_OK) { free(buf.data); return xstr_from_cstr(""); }
    x_string r; r.data = buf.data; r.len = (int64_t)buf.len;
    return r;
}

x_string xstd_http_post(x_string url, x_string body) {
    ensure_curl();
    CURL *c = curl_easy_init();
    if (!c) return xstr_from_cstr("");
    Buf buf; buf_init(&buf);
    curl_easy_setopt(c, CURLOPT_URL, xstr_to_cstr(url));
    curl_easy_setopt(c, CURLOPT_POSTFIELDS, body.data);
    curl_easy_setopt(c, CURLOPT_POSTFIELDSIZE, (long)body.len);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, write_cb);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, &buf);
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(c, CURLOPT_TIMEOUT, 30L);
    curl_easy_setopt(c, CURLOPT_USERAGENT, "x-lang/0.1");
    CURLcode res = curl_easy_perform(c);
    curl_easy_cleanup(c);
    if (res != CURLE_OK) { free(buf.data); return xstr_from_cstr(""); }
    x_string r; r.data = buf.data; r.len = (int64_t)buf.len;
    return r;
}

bool xstd_http_download(x_string url, x_string dest_path) {
    ensure_curl();
    CURL *c = curl_easy_init();
    if (!c) return false;
    FILE *f = fopen(xstr_to_cstr(dest_path), "wb");
    if (!f) { curl_easy_cleanup(c); return false; }
    curl_easy_setopt(c, CURLOPT_URL, xstr_to_cstr(url));
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, NULL);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, f);
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(c, CURLOPT_TIMEOUT, 120L);
    CURLcode res = curl_easy_perform(c);
    long code = 0;
    curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &code);
    fclose(f);
    curl_easy_cleanup(c);
    return res == CURLE_OK && code >= 200 && code < 300;
}
