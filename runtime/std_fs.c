#include "std_fs.h"
#include "std_array.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#if defined(_WIN32)
#include <direct.h>
#include <windows.h>
#define X_MKDIR(p) _mkdir(p)
#else
#include <dirent.h>
#include <unistd.h>
#define X_MKDIR(p) mkdir(p, 0755)
#endif

bool xstd_fs_exists(x_string path) {
    struct stat st;
    return stat(xstr_to_cstr(path), &st) == 0;
}

x_string xstd_fs_read(x_string path) {
    FILE *f = fopen(xstr_to_cstr(path), "rb");
    if (!f) return xstr_from_cstr("");
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    if (sz < 0) { fclose(f); return xstr_from_cstr(""); }
    fseek(f, 0, SEEK_SET);
    char *buf = xrt_alloc((size_t)sz + 1);
    size_t got = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    buf[got] = '\0';
    x_string r; r.data = buf; r.len = (int64_t)got;
    return r;
}

bool xstd_fs_write(x_string path, x_string content) {
    FILE *f = fopen(xstr_to_cstr(path), "wb");
    if (!f) return false;
    size_t written = fwrite(content.data, 1, (size_t)content.len, f);
    fclose(f);
    return written == (size_t)content.len;
}

bool xstd_fs_append(x_string path, x_string content) {
    FILE *f = fopen(xstr_to_cstr(path), "ab");
    if (!f) return false;
    size_t written = fwrite(content.data, 1, (size_t)content.len, f);
    fclose(f);
    return written == (size_t)content.len;
}

bool xstd_fs_remove(x_string path) { return remove(xstr_to_cstr(path)) == 0; }
bool xstd_fs_mkdir(x_string path) { return X_MKDIR(xstr_to_cstr(path)) == 0; }

bool xstd_fs_is_dir(x_string path) {
    struct stat st;
    if (stat(xstr_to_cstr(path), &st) != 0) return false;
#if defined(_WIN32)
    return (GetFileAttributesA(xstr_to_cstr(path)) & FILE_ATTRIBUTE_DIRECTORY) != 0;
#else
    return S_ISDIR(st.st_mode);
#endif
}

x_array *xstd_fs_list_dir(x_string path) {
    x_array *out = xstd_array_new();
#if defined(_WIN32)
    char pattern[1024];
    snprintf(pattern, sizeof(pattern), "%s\\*", xstr_to_cstr(path));
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) return out;
    do {
        if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) continue;
        xstd_array_push_p(out, xstd_box_string(xstr_from_cstr(fd.cFileName)));
    } while (FindNextFileA(h, &fd));
    FindClose(h);
#else
    DIR *d = opendir(xstr_to_cstr(path));
    if (!d) return out;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) continue;
        xstd_array_push_p(out, xstd_box_string(xstr_from_cstr(ent->d_name)));
    }
    closedir(d);
#endif
    return out;
}
