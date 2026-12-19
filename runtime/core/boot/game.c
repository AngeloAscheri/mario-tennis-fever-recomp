// The game clock the shared runtime reads (host.h frame_step_*): counted from presents. Each present adds its interval
// (vsync ticks of 1/60 s: 1 at 60 fps, 2 at 30), so the clock is game time whatever the frame rate.
//
// The world clock (frame_step_world_us: --seconds, MTF_SHOTS=w..., the input script's timed lines, MTF_AB's blocks)
// is that game time from the first present, or with MTF_SEQ_UNTIL the time since its event (core/diag/seqwatch.c).
#include <stdatomic.h>

#include "vk_antilag.h"
#include "vk_reflex_frame.h"
#include "cfg.h"
#include "host.h"
#include "version.h"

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

// ---- The game's frame for NVIDIA Reflex (vk_reflex_frame.c) and AMD Anti-Lag 2 (vk_antilag.c). mkw-recomp marked
// it around Mario Kart World's per-frame virtual. Tennis's engine has no such call: its main thread enters one loop
// (basic+0xb6c240 in 327680) that never returns, and presents from inside it, on the thread that runs the game
// (docs/research.md, "The game's frame"). So a frame starts when the game's present returns: the Reflex sleep and
// SIMULATION_START, and the Anti-Lag 2 input stage, there; the next present marks Reflex's SIMULATION_END.
static _Atomic int in_frame;   // a frame was started and its present has not marked the simulation's end yet

// nvnQueuePresentTexture, before the present: the end of the frame's simulation (its submits are done)
void frame_update_present(void) {
    if (atomic_exchange_explicit(&in_frame, 0, memory_order_relaxed)) vk_rfx_frame_end();
}

// nvnQueuePresentTexture, after it: the next frame starts on the game's thread
void frame_update_presented(void) {
    uint64_t id = vk_be_next_frame_id();
    vk_rfx_frame_start(id);   // the Reflex sleep, then the simulation starts
    vk_al_frame_start(id);    // the Anti-Lag 2 input stage, where the driver may wait
    atomic_store_explicit(&in_frame, 1, memory_order_relaxed);
    lat_mark("frame start");
}
