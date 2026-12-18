// nn::time functions MKW imports that totk-pc-recomp does not replace (ov_system.c has the clocks and calendars).
// The host clock is the network clock (ov_system.c answers StandardNetworkSystemClock from it), so it is accurate and
// the network clock never needs a correction from the ntc service.
#include <stdlib.h>
#include <string.h>

#include "host.h"
#include "platform/platform.h"

// bool StandardNetworkSystemClock::IsAccuracySufficient()
static void ov_accuracy(Cpu *c) { ret_x(c, 1); }

// void GetDeviceLocationName(LocationName *out): char[0x24], the host's time zone (plat_time_zone), else UTC
static void ov_location(Cpu *c) {
    char *out = arg_p(c, 0);
    if (!out) return;
    memset(out, 0, 0x24);
    if (!plat_time_zone(out, 0x24)) memcpy(out, "UTC", 3);
    static int logged;
    if (!logged++) rt_log("time: device location %s", out);
}

// Result LoadTimeZoneRule(TimeZoneRule *out, const LocationName &): MKW converts times with ToCalendarTime, which
// ov_system.c answers in host local time without a rule; the rule is left empty.
static void ov_load_rule(Cpu *c) { ret_x(c, 0); }

// AsyncEnsureNetworkClockAvailabilityTask wraps nn::ntc's correction task (the object's first 0x90 bytes, its
// initialized flag at +0x90). The SDK's Initialize builds that client, which opens the ntc service: Mario Tennis
// Fever's engine calls it (mtf-recomp; MKW only constructed the task and asked for its event), so the runtime keeps
// the whole task. Initialize puts a finish event of the clear mode asked for (an nn::os::SystemEventType in kernel
// memory) at +0, GetFinishEvent hands it out, StartTask finishes at once by signalling it, GetResult reports success,
// Cancel has nothing to stop, and the destructors give the event back. The SDK's code never reads +0 any more.
#define TASK_EVENT 0x0
#define TASK_READY 0x90
static uint64_t fn_clear;
static uint64_t task_free[2][16];   // finished events by clear mode, cleared, for the next task
static int task_nfree[2];
static PlatMutex task_lock = PLAT_MUTEX_INIT;

static uint64_t sdk_fn(const char *name) {
    uint64_t a = ldr_symbol(name);
    if (!a) rt_fatal("time: SDK function %s not found", name);
    return a;
}
static uint64_t task_event(Cpu *c, uint64_t self, int autoclear) {
    if (!LD8(self + TASK_READY)) {
        int k = autoclear != 0;
        plat_mutex_lock(&task_lock);
        uint64_t ev = task_nfree[k] ? task_free[k][--task_nfree[k]] : 0;
        plat_mutex_unlock(&task_lock);
        if (!ev) ev = (uint64_t)(uintptr_t)mem_kernel_alloc(0x100, 16);
        if (!ev) rt_fatal("time: no memory for the clock task's event");
        kern_bind_system_event(c, ev, k);
        ST64(self + TASK_EVENT, ev);
        ST64(self + TASK_EVENT + 8, (uint64_t)k);
        ST8(self + TASK_READY, 1);
    }
    return LD64(self + TASK_EVENT);
}
// void Initialize(nn::os::EventClearMode mode): 0 manual, 1 auto clear; a second Initialize does nothing, as the SDK's
static void ov_task_init(Cpu *c) { task_event(c, arg_x(c, 0), (int)arg_x(c, 1) == 1); }
// nn::os::SystemEvent &GetFinishEvent(): made here when the task was not initialized (MKW's use), manual clear
static void ov_task_event(Cpu *c) { ret_x(c, task_event(c, arg_x(c, 0), 0)); }
// Result StartTask(): done at once
static void ov_task_start(Cpu *c) {
    kern_signal_system_event(task_event(c, arg_x(c, 0), 0));
    ret_x(c, 0);
}
static void ov_task_result(Cpu *c) { ret_x(c, 0); }
static void ov_task_cancel(Cpu *c) { (void)c; }
// ~AsyncEnsureNetworkClockAvailabilityTask()
static void ov_task_destroy(Cpu *c) {
    uint64_t self = arg_x(c, 0);
    if (!LD8(self + TASK_READY)) return;
    uint64_t ev = LD64(self + TASK_EVENT);
    int k = LD64(self + TASK_EVENT + 8) != 0;
    if (!fn_clear) fn_clear = sdk_fn("_ZN2nn2os16ClearSystemEventEPNS0_15SystemEventTypeE");
    rt_call(c, fn_clear, 1, ev);
    plat_mutex_lock(&task_lock);
    if (task_nfree[k] < 16) task_free[k][task_nfree[k]++] = ev;
    plat_mutex_unlock(&task_lock);
    ST8(self + TASK_READY, 0);
}

HOST_OVERRIDE("_ZN2nn4time26StandardNetworkSystemClock20IsAccuracySufficientEv", ov_accuracy);
HOST_OVERRIDE("_ZN2nn4time21GetDeviceLocationNameEPNS0_12LocationNameE", ov_location);
HOST_OVERRIDE("_ZN2nn4time16LoadTimeZoneRuleEPNS0_12TimeZoneRuleERKNS0_12LocationNameE", ov_load_rule);
HOST_OVERRIDE("_ZN2nn4time39AsyncEnsureNetworkClockAvailabilityTask9StartTaskEv", ov_task_start);
HOST_OVERRIDE("_ZN2nn4time39AsyncEnsureNetworkClockAvailabilityTask9GetResultEv", ov_task_result);
// mtf-recomp: the rest of the task (above)
HOST_OVERRIDE("_ZN2nn4time39AsyncEnsureNetworkClockAvailabilityTask10InitializeENS_2os14EventClearModeE", ov_task_init);
HOST_OVERRIDE("_ZN2nn4time39AsyncEnsureNetworkClockAvailabilityTask14GetFinishEventEv", ov_task_event);
HOST_OVERRIDE("_ZN2nn4time39AsyncEnsureNetworkClockAvailabilityTask6CancelEv", ov_task_cancel);
HOST_OVERRIDE("_ZN2nn4time39AsyncEnsureNetworkClockAvailabilityTaskD1Ev", ov_task_destroy);
HOST_OVERRIDE("_ZN2nn4time39AsyncEnsureNetworkClockAvailabilityTaskD2Ev", ov_task_destroy);
