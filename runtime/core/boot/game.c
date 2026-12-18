// The game clock the shared runtime reads (host.h frame_step_*): counted from presents. Each present adds its interval
// (vsync ticks of 1/60 s: 1 at 60 fps, 2 at 30), so the clock is game time whatever the frame rate.
//
// The world clock (frame_step_world_us: --seconds, MTF_SHOTS=w..., the input script's timed lines, MTF_AB's blocks)
// is that game time from the first present, or with MTF_SEQ_UNTIL the time since its event (core/diag/seqwatch.c).
#include <stdatomic.h>

#include "cfg.h"
#include "host.h"

static _Atomic uint64_t ticks;   // game time since the first present, in 60 Hz ticks
static _Atomic int last_interval = 1;

int64_t frame_step_world_us(void) {
    static int seq = -1;
    if (seq < 0) {
        const char *u = cfg_get("MTF_SEQ_UNTIL");
        seq = u && *u;
    }
    if (seq) return seqwatch_since_us();
    uint64_t t = atomic_load_explicit(&ticks, memory_order_relaxed);
    return t ? (int64_t)(t * 1000000 / GAME_TICK_HZ) : -1;
}

int64_t frame_ab_clock_us(void) { return frame_step_world_us(); }

// Game time in 60 Hz ticks: the input script and the codec count in them.
uint64_t frame_step_ticks(void) { return atomic_load_explicit(&ticks, memory_order_relaxed); }

int frame_present_interval(void) { return atomic_load_explicit(&last_interval, memory_order_relaxed); }

void frame_step_present(uint64_t display_ns, int interval) {
    (void)display_ns;
    int iv = interval > 0 ? interval : 1;
    atomic_store_explicit(&last_interval, iv, memory_order_relaxed);
    atomic_fetch_add_explicit(&ticks, (uint64_t)iv, memory_order_relaxed);
}
