#ifndef X_STD_SYNC_H
#define X_STD_SYNC_H
#include "xruntime.h"
#include <stdint.h>

/* Threads, channels and mutexes. Threads are OS threads; channels are
 * bounded FIFO queues (blocking send/recv). Mutexes and threads are
 * identified by small integer ids so they need no extra language types. */

/* spawn f(args): used by compiler-generated trampolines */
int64_t xrt_thread_spawn(void (*fn)(void *), void *arg);
void xstd_sync_join(int64_t thread_id);
void xstd_sync_sleep_ms(int64_t ms);

int64_t xstd_sync_mutex(void);
void xstd_sync_lock(int64_t mutex_id);
void xstd_sync_unlock(int64_t mutex_id);

x_chan *xstd_sync_chan(int64_t capacity);
void xstd_sync_send_i(x_chan *c, int64_t v);
void xstd_sync_send_f(x_chan *c, double v);
void xstd_sync_send_p(x_chan *c, void *v);
int64_t xstd_sync_recv_i(x_chan *c);
double xstd_sync_recv_f(x_chan *c);
void *xstd_sync_recv_p(x_chan *c);
void xstd_sync_close(x_chan *c);
bool xstd_sync_drained(x_chan *c); /* closed and empty: nothing more will arrive */
/* Blocks until a value is available (true) or the channel is closed and empty
 * (false). `for sync::wait(c) { let v = sync::recv(c) ... }` is the receive loop. */
bool xstd_sync_wait(x_chan *c);

#endif
