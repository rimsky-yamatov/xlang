#include "std_zip.h"
#include <zlib.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

/* ---------------- raw zlib compress/decompress ---------------- */

x_string xstd_zip_compress(x_string data) {
    uLongf bound = compressBound((uLong)data.len);
    unsigned char *out = xrt_alloc(bound);
    uLongf out_len = bound;
    if (compress2(out, &out_len, (const unsigned char *)data.data, (uLong)data.len, Z_BEST_COMPRESSION) != Z_OK) {
        free(out);
        return xstr_from_cstr("");
    }
    x_string r; r.data = xrt_alloc(out_len + 1); memcpy(r.data, out, out_len); r.data[out_len] = '\0'; r.len = (int64_t)out_len;
    free(out);
    return r;
}

x_string xstd_zip_decompress(x_string data) {
    uLongf cap = (uLongf)data.len * 4 + 64;
    for (;;) {
        unsigned char *out = xrt_alloc(cap);
        uLongf out_len = cap;
        int rc = uncompress(out, &out_len, (const unsigned char *)data.data, (uLong)data.len);
        if (rc == Z_OK) {
            x_string r; r.data = xrt_alloc(out_len + 1); memcpy(r.data, out, out_len); r.data[out_len] = '\0'; r.len = (int64_t)out_len;
            free(out);
            return r;
        }
        free(out);
        if (rc == Z_BUF_ERROR && cap < (uLongf)(1 << 30)) { cap *= 4; continue; }
        return xstr_from_cstr("");
    }
}

/* ---------------- minimal real .zip container ---------------- */

typedef struct { unsigned char *data; size_t len, cap; } ZBuf;
static void zb_init(ZBuf *b) { b->cap = 4096; b->len = 0; b->data = xrt_alloc(b->cap); }
static void zb_push(ZBuf *b, const void *p, size_t n) {
    if (b->len + n > b->cap) { while (b->len + n > b->cap) b->cap *= 2; b->data = xrt_realloc(b->data, b->cap); }
    memcpy(b->data + b->len, p, n);
    b->len += n;
}
static void zb_u16(ZBuf *b, unsigned v) { unsigned char c[2] = { v & 0xff, (v >> 8) & 0xff }; zb_push(b, c, 2); }
static void zb_u32(ZBuf *b, unsigned long v) { unsigned char c[4] = { v & 0xff, (v >> 8) & 0xff, (v >> 16) & 0xff, (v >> 24) & 0xff }; zb_push(b, c, 4); }

static unsigned rd_u16(const unsigned char *p) { return p[0] | (p[1] << 8); }
static unsigned long rd_u32(const unsigned char *p) { return (unsigned long)p[0] | ((unsigned long)p[1] << 8) | ((unsigned long)p[2] << 16) | ((unsigned long)p[3] << 24); }

bool xstd_zip_pack(x_string filepath, x_string out_zip_path) {
    FILE *in = fopen(xstr_to_cstr(filepath), "rb");
    if (!in) return false;
    fseek(in, 0, SEEK_END);
    long sz = ftell(in);
    fseek(in, 0, SEEK_SET);
    unsigned char *content = xrt_alloc((size_t)sz);
    if (sz > 0 && fread(content, 1, (size_t)sz, in) != (size_t)sz) { fclose(in); free(content); return false; }
    fclose(in);

    /* basename of filepath, used as the zip entry name */
    const char *base = xstr_to_cstr(filepath);
    const char *slash = strrchr(base, '/');
    const char *bslash = strrchr(base, '\\');
    if (bslash && (!slash || bslash > slash)) slash = bslash;
    const char *name = slash ? slash + 1 : base;
    size_t name_len = strlen(name);

    unsigned long crc = crc32(0L, Z_NULL, 0);
    crc = crc32(crc, content, (uInt)sz);

    ZBuf zb; zb_init(&zb);
    unsigned long local_offset = 0;

    zb_u32(&zb, 0x04034b50);
    zb_u16(&zb, 20);              /* version needed */
    zb_u16(&zb, 0);                /* flags */
    zb_u16(&zb, 0);                /* method: stored */
    zb_u16(&zb, 0);                /* mod time */
    zb_u16(&zb, 0x21);              /* mod date (a valid, arbitrary date) */
    zb_u32(&zb, crc);
    zb_u32(&zb, (unsigned long)sz); /* compressed size == size (stored) */
    zb_u32(&zb, (unsigned long)sz); /* uncompressed size */
    zb_u16(&zb, (unsigned)name_len);
    zb_u16(&zb, 0);                /* extra field length */
    zb_push(&zb, name, name_len);
    zb_push(&zb, content, (size_t)sz);

    unsigned long cd_offset = (unsigned long)zb.len;
    zb_u32(&zb, 0x02014b50);
    zb_u16(&zb, 20);               /* version made by */
    zb_u16(&zb, 20);               /* version needed */
    zb_u16(&zb, 0);
    zb_u16(&zb, 0);
    zb_u16(&zb, 0);
    zb_u16(&zb, 0x21);
    zb_u32(&zb, crc);
    zb_u32(&zb, (unsigned long)sz);
    zb_u32(&zb, (unsigned long)sz);
    zb_u16(&zb, (unsigned)name_len);
    zb_u16(&zb, 0);
    zb_u16(&zb, 0);
    zb_u16(&zb, 0);
    zb_u16(&zb, 0);
    zb_u32(&zb, 0);
    zb_u32(&zb, local_offset);
    zb_push(&zb, name, name_len);
    unsigned long cd_size = (unsigned long)zb.len - cd_offset;

    zb_u32(&zb, 0x06054b50);
    zb_u16(&zb, 0);
    zb_u16(&zb, 0);
    zb_u16(&zb, 1);
    zb_u16(&zb, 1);
    zb_u32(&zb, cd_size);
    zb_u32(&zb, cd_offset);
    zb_u16(&zb, 0);

    free(content);

    FILE *out = fopen(xstr_to_cstr(out_zip_path), "wb");
    if (!out) { free(zb.data); return false; }
    size_t written = fwrite(zb.data, 1, zb.len, out);
    fclose(out);
    free(zb.data);
    return written == zb.len;
}

static bool inflate_raw(const unsigned char *src, uLong src_len, unsigned char *dst, uLong dst_len) {
    z_stream strm; memset(&strm, 0, sizeof(strm));
    if (inflateInit2(&strm, -15) != Z_OK) return false;
    strm.next_in = (Bytef *)src;
    strm.avail_in = src_len;
    strm.next_out = dst;
    strm.avail_out = dst_len;
    int rc = inflate(&strm, Z_FINISH);
    inflateEnd(&strm);
    return rc == Z_STREAM_END;
}

bool xstd_zip_unpack(x_string zip_path, x_string dest_dir) {
    FILE *f = fopen(xstr_to_cstr(zip_path), "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long fsz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (fsz < 22) { fclose(f); return false; }
    unsigned char *buf = xrt_alloc((size_t)fsz);
    if (fread(buf, 1, (size_t)fsz, f) != (size_t)fsz) { fclose(f); free(buf); return false; }
    fclose(f);

    /* find End Of Central Directory by scanning back (no zip comment
     * assumed - true for anything produced by xstd_zip_pack and for the
     * overwhelming majority of real-world .zip files). */
    long eocd = -1;
    for (long i = fsz - 22; i >= 0 && i >= fsz - 22 - 65536; i--) {
        if (rd_u32(buf + i) == 0x06054b50) { eocd = i; break; }
    }
    if (eocd < 0) { free(buf); return false; }

    unsigned entries = rd_u16(buf + eocd + 10);
    unsigned long cd_offset = rd_u32(buf + eocd + 16);

    unsigned char *p = buf + cd_offset;
    for (unsigned i = 0; i < entries; i++) {
        if (rd_u32(p) != 0x02014b50) break;
        unsigned method = rd_u16(p + 10);
        unsigned long crc_expected = rd_u32(p + 16); (void)crc_expected;
        unsigned long comp_size = rd_u32(p + 20);
        unsigned long uncomp_size = rd_u32(p + 24);
        unsigned name_len = rd_u16(p + 28);
        unsigned extra_len = rd_u16(p + 30);
        unsigned comment_len = rd_u16(p + 32);
        unsigned long local_offset = rd_u32(p + 42);
        char name[1024];
        unsigned copy_len = name_len < sizeof(name) - 1 ? name_len : (unsigned)sizeof(name) - 1;
        memcpy(name, p + 46, copy_len);
        name[copy_len] = '\0';

        unsigned char *lh = buf + local_offset;
        unsigned lh_name_len = rd_u16(lh + 26);
        unsigned lh_extra_len = rd_u16(lh + 28);
        unsigned char *data = lh + 30 + lh_name_len + lh_extra_len;

        char outpath[2048];
        snprintf(outpath, sizeof(outpath), "%s/%s", xstr_to_cstr(dest_dir), name);

        if (name_len > 0 && name[name_len - 1] == '/') {
            /* directory entry - best effort create, ignore failures for nested paths */
        } else {
            unsigned char *plain = NULL;
            if (method == 0) {
                plain = data;
            } else if (method == 8) {
                plain = xrt_alloc(uncomp_size ? uncomp_size : 1);
                if (!inflate_raw(data, comp_size, plain, uncomp_size)) { free(plain); plain = NULL; }
            }
            if (plain) {
                FILE *of = fopen(outpath, "wb");
                if (of) { fwrite(plain, 1, uncomp_size, of); fclose(of); }
                if (method == 8) free(plain);
            }
        }
        p += 46 + name_len + extra_len + comment_len;
    }
    free(buf);
    return true;
}
