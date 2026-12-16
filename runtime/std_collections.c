#include "std_array.h"
#include "std_map.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

/* ---------------- array ---------------- */

x_array *xstd_array_new(void) {
    x_array *a = xrt_alloc(sizeof(x_array));
    a->cap = 8;
    a->len = 0;
    a->data = xrt_alloc(sizeof(x_cell) * (size_t)a->cap);
    return a;
}

static void array_grow_if_needed(x_array *a) {
    if (a->len < a->cap) return;
    a->cap = a->cap ? a->cap * 2 : 8;
    a->data = xrt_realloc(a->data, sizeof(x_cell) * (size_t)a->cap);
}

static void bounds_check(x_array *a, int64_t idx, const char *op) {
    if (idx < 0 || idx >= a->len) {
        fprintf(stderr, "x runtime: array index %lld out of bounds (len=%lld) in %s\n", (long long)idx, (long long)a->len, op);
        exit(1);
    }
}

int64_t xstd_array_len(x_array *a) { return a->len; }

void xstd_array_push_i(x_array *a, int64_t v) { array_grow_if_needed(a); a->data[a->len++].i = v; }
void xstd_array_push_f(x_array *a, double v)  { array_grow_if_needed(a); a->data[a->len++].f = v; }
void xstd_array_push_p(x_array *a, void *v)   { array_grow_if_needed(a); a->data[a->len++].p = v; }

int64_t xstd_array_get_i(x_array *a, int64_t idx) { bounds_check(a, idx, "get"); return a->data[idx].i; }
double  xstd_array_get_f(x_array *a, int64_t idx) { bounds_check(a, idx, "get"); return a->data[idx].f; }
void   *xstd_array_get_p(x_array *a, int64_t idx) { bounds_check(a, idx, "get"); return a->data[idx].p; }

void xstd_array_set_i(x_array *a, int64_t idx, int64_t v) { bounds_check(a, idx, "set"); a->data[idx].i = v; }
void xstd_array_set_f(x_array *a, int64_t idx, double v)  { bounds_check(a, idx, "set"); a->data[idx].f = v; }
void xstd_array_set_p(x_array *a, int64_t idx, void *v)   { bounds_check(a, idx, "set"); a->data[idx].p = v; }

int64_t xstd_array_pop_i(x_array *a) { bounds_check(a, a->len - 1, "pop"); return a->data[--a->len].i; }
double  xstd_array_pop_f(x_array *a) { bounds_check(a, a->len - 1, "pop"); return a->data[--a->len].f; }
void   *xstd_array_pop_p(x_array *a) { bounds_check(a, a->len - 1, "pop"); return a->data[--a->len].p; }

static int cmp_i(const void *a, const void *b) {
    int64_t x = ((const x_cell *)a)->i, y = ((const x_cell *)b)->i;
    return x < y ? -1 : x > y ? 1 : 0;
}
static int cmp_f(const void *a, const void *b) {
    double x = ((const x_cell *)a)->f, y = ((const x_cell *)b)->f;
    return x < y ? -1 : x > y ? 1 : 0;
}
void xstd_array_sort_i(x_array *a) { qsort(a->data, (size_t)a->len, sizeof(x_cell), cmp_i); }
void xstd_array_sort_f(x_array *a) { qsort(a->data, (size_t)a->len, sizeof(x_cell), cmp_f); }

/* ---------------- map ---------------- */

#define X_MAP_BUCKETS 256

x_map *xstd_map_new(void) {
    x_map *m = xrt_alloc(sizeof(x_map));
    m->bucket_count = X_MAP_BUCKETS;
    m->buckets = xrt_alloc(sizeof(x_map_entry *) * (size_t)m->bucket_count);
    m->count = 0;
    return m;
}

static uint64_t hash_str(const char *s) {
    uint64_t h = 1469598103934665603ULL; /* FNV-1a */
    while (*s) { h ^= (unsigned char)*s++; h *= 1099511628211ULL; }
    return h;
}

static x_map_entry *map_find(x_map *m, const char *key) {
    uint64_t h = hash_str(key) % (uint64_t)m->bucket_count;
    for (x_map_entry *e = m->buckets[h]; e; e = e->next)
        if (strcmp(e->key, key) == 0) return e;
    return NULL;
}

static x_map_entry *map_find_or_create(x_map *m, const char *key) {
    x_map_entry *e = map_find(m, key);
    if (e) return e;
    uint64_t h = hash_str(key) % (uint64_t)m->bucket_count;
    e = xrt_alloc(sizeof(x_map_entry));
    e->key = xrt_alloc(strlen(key) + 1);
    strcpy(e->key, key);
    e->next = m->buckets[h];
    m->buckets[h] = e;
    m->count++;
    return e;
}

int64_t xstd_map_len(x_map *m) { return m->count; }
bool xstd_map_has(x_map *m, const char *key) { return map_find(m, key) != NULL; }

void xstd_map_set_i(x_map *m, const char *key, int64_t v) { map_find_or_create(m, key)->value.i = v; }
void xstd_map_set_f(x_map *m, const char *key, double v)  { map_find_or_create(m, key)->value.f = v; }
void xstd_map_set_p(x_map *m, const char *key, void *v)   { map_find_or_create(m, key)->value.p = v; }

int64_t xstd_map_get_i(x_map *m, const char *key) { x_map_entry *e = map_find(m, key); return e ? e->value.i : 0; }
double  xstd_map_get_f(x_map *m, const char *key) { x_map_entry *e = map_find(m, key); return e ? e->value.f : 0.0; }
void   *xstd_map_get_p(x_map *m, const char *key) { x_map_entry *e = map_find(m, key); return e ? e->value.p : NULL; }
