#include "std_sync.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <windows.h>
typedef CRITICAL_SECTION x_mtx;
/* Condition variables (Vista+) are missing from TinyCC's Windows headers, so a
 * "wait" releases the lock, sleeps a millisecond and re-acquires it; every
 * caller re-checks its predicate in a loop, which makes this correct (if not
 * the fastest) and broadcast a no-op. */
typedef int x_cnd;
static void mtx_init_(x_mtx *m) { InitializeCriticalSection(m); }
static void mtx_lock_(x_mtx *m) { EnterCriticalSection(m); }
static void mtx_unlock_(x_mtx *m) { LeaveCriticalSection(m); }
static void cnd_init_(x_cnd *c) { (void)c; }
static void cnd_wait_(x_cnd *c, x_mtx *m) { (void)c; LeaveCriticalSection(m); Sleep(1); EnterCriticalSection(m); }
static void cnd_broadcast_(x_cnd *c) { (void)c; }
typedef HANDLE x_thr;
typedef struct { void (*fn)(void *); void *arg; } thr_start;
static DWORD WINAPI thr_entry(LPVOID p) { thr_start s = *(thr_start *)p; free(p); s.fn(s.arg); return 0; }
static x_thr thr_create(void (*fn)(void *), void *arg) {
    thr_start *s = malloc(sizeof(*s)); s->fn = fn; s->arg = arg;
    return CreateThread(NULL, 0, thr_entry, s, 0, NULL);
}
static void thr_join(x_thr t) { WaitForSingleObject(t, INFINITE); CloseHandle(t); }
static void sleep_ms_(int64_t ms) { Sleep((DWORD)ms); }
#else
#include <pthread.h>
#include <time.h>
typedef pthread_mutex_t x_mtx;
typedef pthread_cond_t x_cnd;
static void mtx_init_(x_mtx *m) { pthread_mutex_init(m, NULL); }
static void mtx_lock_(x_mtx *m) { pthread_mutex_lock(m); }
static void mtx_unlock_(x_mtx *m) { pthread_mutex_unlock(m); }
static void cnd_init_(x_cnd *c) { pthread_cond_init(c, NULL); }
static void cnd_wait_(x_cnd *c, x_mtx *m) { pthread_cond_wait(c, m); }
static void cnd_broadcast_(x_cnd *c) { pthread_cond_broadcast(c); }
typedef pthread_t x_thr;
typedef struct { void (*fn)(void *); void *arg; } thr_start;
static void *thr_entry(void *p) { thr_start s = *(thr_start *)p; free(p); s.fn(s.arg); return NULL; }
static x_thr thr_create(void (*fn)(void *), void *arg) {
    thr_start *s = malloc(sizeof(*s)); s->fn = fn; s->arg = arg;
    pthread_t t;
    if (pthread_create(&t, NULL, thr_entry, s) != 0) { fprintf(stderr, "x runtime: cannot create a thread\n"); exit(1); }
    return t;
}
static void thr_join(x_thr t) { pthread_join(t, NULL); }
static void sleep_ms_(int64_t ms) {
    struct timespec ts; ts.tv_sec = (time_t)(ms / 1000); ts.tv_nsec = (long)(ms % 1000) * 1000000L;
    nanosleep(&ts, NULL);
}
#endif

/* ---------- handle tables (guarded by one global lock) ---------- */

static x_mtx g_tab_lock;
static int g_tab_ready = 0;
static x_thr *g_threads = NULL; static unsigned char *g_joined = NULL; static int64_t g_nthreads = 0, g_thr_cap = 0;
static x_mtx **g_mutexes = NULL; static int64_t g_nmutexes = 0, g_mtx_cap = 0;

static void tab_init(void) {
    /* first use happens on the main thread before any thread exists in
     * practice (spawn/mutex are called from the starting thread) */
    if (!g_tab_ready) { mtx_init_(&g_tab_lock); g_tab_ready = 1; }
}

int64_t xrt_thread_spawn(void (*fn)(void *), void *arg) {
    tab_init();
    mtx_lock_(&g_tab_lock);
    if (g_nthreads == g_thr_cap) {
        g_thr_cap = g_thr_cap ? g_thr_cap * 2 : 16;
        g_threads = realloc(g_threads, sizeof(x_thr) * (size_t)g_thr_cap);
        g_joined = realloc(g_joined, (size_t)g_thr_cap);
    }
    int64_t id = ++g_nthreads;
    g_joined[id - 1] = 0;
    g_threads[id - 1] = thr_create(fn, arg);
    mtx_unlock_(&g_tab_lock);
    return id;
}

void xstd_sync_join(int64_t id) {
    tab_init();
    mtx_lock_(&g_tab_lock);
    if (id < 1 || id > g_nthreads) { mtx_unlock_(&g_tab_lock); fprintf(stderr, "x runtime: sync::join: invalid thread id %lld\n", (long long)id); exit(1); }
    int already = g_joined[id - 1];
    g_joined[id - 1] = 1;
    x_thr t = g_threads[id - 1];
    mtx_unlock_(&g_tab_lock);
    if (!already) thr_join(t);
}

void xstd_sync_sleep_ms(int64_t ms) { if (ms > 0) sleep_ms_(ms); }

int64_t xstd_sync_mutex(void) {
    tab_init();
    x_mtx *m = malloc(sizeof(x_mtx));
    mtx_init_(m);
    mtx_lock_(&g_tab_lock);
    if (g_nmutexes == g_mtx_cap) { g_mtx_cap = g_mtx_cap ? g_mtx_cap * 2 : 16; g_mutexes = realloc(g_mutexes, sizeof(x_mtx *) * (size_t)g_mtx_cap); }
    g_mutexes[g_nmutexes++] = m;
    int64_t id = g_nmutexes;
    mtx_unlock_(&g_tab_lock);
    return id;
}

static x_mtx *mutex_by_id(int64_t id) {
    mtx_lock_(&g_tab_lock);
    x_mtx *m = (id >= 1 && id <= g_nmutexes) ? g_mutexes[id - 1] : NULL;
    mtx_unlock_(&g_tab_lock);
    if (!m) { fprintf(stderr, "x runtime: invalid mutex id %lld\n", (long long)id); exit(1); }
    return m;
}
void xstd_sync_lock(int64_t id) { mtx_lock_(mutex_by_id(id)); }
void xstd_sync_unlock(int64_t id) { mtx_unlock_(mutex_by_id(id)); }

/* ---------- channels ---------- */

typedef union { int64_t i; double f; void *p; } slot;
struct x_chan {
    x_mtx lock;
    x_cnd not_empty, not_full;
    slot *buf;
    int64_t cap, head, count;
    int closed;
};

x_chan *xstd_sync_chan(int64_t capacity) {
    if (capacity < 1) capacity = 1;
    x_chan *c = xrt_alloc(sizeof(x_chan));
    mtx_init_(&c->lock); cnd_init_(&c->not_empty); cnd_init_(&c->not_full);
    c->buf = xrt_alloc(sizeof(slot) * (size_t)capacity);
    c->cap = capacity;
    return c;
}

static void chan_send(x_chan *c, slot v) {
    mtx_lock_(&c->lock);
    while (c->count == c->cap && !c->closed) cnd_wait_(&c->not_full, &c->lock);
    if (c->closed) { mtx_unlock_(&c->lock); fprintf(stderr, "x runtime: send on a closed channel\n"); exit(1); }
    c->buf[(c->head + c->count) % c->cap] = v;
    c->count++;
    cnd_broadcast_(&c->not_empty);
    mtx_unlock_(&c->lock);
}

/* blocks until a value arrives; once the channel is closed and empty it
 * returns a zero slot (use sync::drained to tell the difference) */
static slot chan_recv(x_chan *c) {
    slot v; memset(&v, 0, sizeof(v));
    mtx_lock_(&c->lock);
    while (c->count == 0 && !c->closed) cnd_wait_(&c->not_empty, &c->lock);
    if (c->count > 0) {
        v = c->buf[c->head];
        c->head = (c->head + 1) % c->cap;
        c->count--;
        cnd_broadcast_(&c->not_full);
    }
    mtx_unlock_(&c->lock);
    return v;
}

void xstd_sync_send_i(x_chan *c, int64_t v) { slot s; s.i = v; chan_send(c, s); }
void xstd_sync_send_f(x_chan *c, double v) { slot s; s.f = v; chan_send(c, s); }
void xstd_sync_send_p(x_chan *c, void *v) { slot s; s.p = v; chan_send(c, s); }
int64_t xstd_sync_recv_i(x_chan *c) { return chan_recv(c).i; }
double xstd_sync_recv_f(x_chan *c) { return chan_recv(c).f; }
void *xstd_sync_recv_p(x_chan *c) { return chan_recv(c).p; }

void xstd_sync_close(x_chan *c) {
    mtx_lock_(&c->lock);
    c->closed = 1;
    cnd_broadcast_(&c->not_empty);
    cnd_broadcast_(&c->not_full);
    mtx_unlock_(&c->lock);
}

bool xstd_sync_drained(x_chan *c) {
    mtx_lock_(&c->lock);
    bool d = c->closed && c->count == 0;
    mtx_unlock_(&c->lock);
    return d;
}

bool xstd_sync_wait(x_chan *c) {
    mtx_lock_(&c->lock);
    while (c->count == 0 && !c->closed) cnd_wait_(&c->not_empty, &c->lock);
    bool has = c->count > 0;
    mtx_unlock_(&c->lock);
    return has;
}
