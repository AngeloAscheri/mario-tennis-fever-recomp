// --probe-services, the overrides only Mario Tennis Fever imports (ov_tennis_list.h): nn::ro's registration, friends'
// notification queue and invitations offline, the profanity filter, nfp as a console with no NFC reader, oe's
// notification messages and default resolution, a user with no profile picture, the hid calls MKW never made (one
// npad state, supported styles, controller colours, Joy-Con assignment), and the network clock task as Tennis drives
// it (Initialize, its own finish event, the destructor). The codec overloads are probed with the VP9 decode
// (ov_services_probe.c) and the fatal children (ov_probe.c); nn::ro::LoadModule runs at every boot (ov_mtf.c).
#include <stdio.h>
#include <string.h>

#include "cfg.h"
#include "host.h"
#include "ov.h"
#include "ov_probe.h"

#define CHECK(ok, ...) ovp_check(ok, __VA_ARGS__)
#define CALL OVP_CALL

#define FRIENDS_R_UNAVAILABLE (121u | (1u << 9))   // ov_mtf.c
#define NFP_R_DEVICE_NOT_FOUND 0x8073u             // ov_system.c
#define ACCOUNT_R_NO_IMAGE (124u | (100u << 9))    // ov_system.c

static uint64_t U(const void *p) { return (uint64_t)(uintptr_t)p; }

static uint64_t sdk(const char *name) {
    uint64_t a = ldr_symbol(name);
    if (!a) rt_fatal("probe-services: the SDK exports no %s", name);
    return a;
}

// nn::os::TryWaitSystemEvent on a guest SystemEventType
static int signalled(uint64_t ev) {
    return (uint8_t)rt_call(ovp_cpu(), sdk("_ZN2nn2os18TryWaitSystemEventEPNS0_15SystemEventTypeE"), 1, ev);
}

// ---- every call with writable guest buffers in x0..x7, its result against the table
static void probe_tennis_table(void) {
    enum { VOID = -1 };
    static const struct { const char *key; int64_t want; } cases[] = {
        {"ro::RegisterModuleInfo", 0}, {"ngc::ProfanityFilter::Initialize", 0},
        {"friends::NotificationQueue::Initialize", 0}, {"friends::NotificationQueue::Pop", FRIENDS_R_UNAVAILABLE},
        {"friends::TryPopFriendInvitationNotificationInfo", 0}, {"friends::DeclareOpenOnlinePlaySession", 0},
        {"friends::DeclareCloseOnlinePlaySession", 0}, {"friends::StartFriendInvitation", FRIENDS_R_UNAVAILABLE},
        {"friends::UpdateFriendInfo", FRIENDS_R_UNAVAILABLE}, {"friends::NotificationQueue::Finalize", VOID},
        {"nfp::StartDetection", NFP_R_DEVICE_NOT_FOUND}, {"nfp::StopDetection", NFP_R_DEVICE_NOT_FOUND},
        {"nfp::Unmount", NFP_R_DEVICE_NOT_FOUND}, {"nfp::Flush", NFP_R_DEVICE_NOT_FOUND},
        {"nfp::Restore", NFP_R_DEVICE_NOT_FOUND}, {"nfp::GetNpadId", NFP_R_DEVICE_NOT_FOUND},
        {"nfp::GetTagInfo", NFP_R_DEVICE_NOT_FOUND}, {"nfp::GetModelInfo", NFP_R_DEVICE_NOT_FOUND},
        {"nfp::GetCommonInfo", NFP_R_DEVICE_NOT_FOUND}, {"nfp::GetRegisterInfo", NFP_R_DEVICE_NOT_FOUND},
        {"nfp::OpenApplicationArea", NFP_R_DEVICE_NOT_FOUND}, {"nfp::GetApplicationArea", NFP_R_DEVICE_NOT_FOUND},
        {"nfp::SetApplicationArea", NFP_R_DEVICE_NOT_FOUND}, {"nfp::CreateApplicationArea", NFP_R_DEVICE_NOT_FOUND},
        {"nfp::StartRestorer", NFP_R_DEVICE_NOT_FOUND}, {"nfp::StartGameDataEraser", NFP_R_DEVICE_NOT_FOUND},
        {"nfp::StartNicknameAndOwnerSettings", NFP_R_DEVICE_NOT_FOUND}, {"nfp::GetDeviceState", 0},
        {"hid::SetNpadHandheldActivationMode", VOID}, {"hid::SetNpadJoyAssignmentModeSingle(type)", VOID},
        {"hid::SetNpadJoyAssignmentModeSingle", VOID}, {"hid::SetNpadJoyAssignmentModeSingle(out)", 0},
        {"hid::SetNpadJoyAssignmentModeDual", VOID}, {"hid::MergeSingleJoyAsDualJoy", 0},
        {"hid::SetGyroscopeZeroDriftMode", VOID}, {"hid::InitializeKeyboard", VOID}, {"hid::InitializeMouse", VOID},
        {"hid::ShowControllerStrapGuide", VOID},
    };
    uint8_t *b = ovp_alloc(8 * 0x400);
    int bad = 0;
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        memset(b, 0, 8 * 0x400);
        uint64_t r = CALL(cases[i].key, U(b), U(b + 0x400), U(b + 0x800), U(b + 0xc00), U(b + 0x1000), U(b + 0x1400),
                          U(b + 0x1800), U(b + 0x1c00));
        if (cases[i].want != VOID && (uint32_t)r != (uint32_t)cases[i].want) {
            bad++;
            CHECK(0, "%s returned %#x, not %#x", cases[i].key, (uint32_t)r, (uint32_t)cases[i].want);
        }
    }
    printf("tennis: ro, friends, ngc, nfp and hid settings: %d of %d results as expected\n",
           (int)(sizeof cases / sizeof *cases) - bad, (int)(sizeof cases / sizeof *cases));
}

// ---- outputs and events
static void probe_tennis_outputs(void) {
    uint64_t *u = ovp_alloc(64);
    memset(u, 0x55, 64);
    CHECK(CALL("ro::GetBufferSize", U(u), 0) == 0 && u[0] == 0, "ro::GetBufferSize: %#llx", (unsigned long long)u[0]);
    CHECK(CALL("ro::Initialize", 0) == 0, "ro::Initialize");

    // friends: the queue's uid is the local user's; its event and the invitation event are real and never fire
    uint64_t uid[2];
    account_uid(uid);
    Cpu *gc = ovp_cpu();
    CALL("friends::NotificationQueue::GetUid", U(u));
    CHECK(gc->x[0] == uid[0] && gc->x[1] == uid[1], "NotificationQueue::GetUid is not the local user");
    uint64_t qev = CALL("friends::NotificationQueue::GetSystemEvent", U(u));
    uint64_t iev = CALL("friends::GetFriendInvitationNotificationEvent", 0);
    CHECK(qev && iev && qev != iev && !signalled(qev) && !signalled(iev), "friends events %#llx %#llx",
          (unsigned long long)qev, (unsigned long long)iev);
    CHECK(CALL("friends::NotificationQueue::GetSystemEvent", U(u)) == qev, "the queue's event changed");

    // nfp: Init after Initialize, None after Finalize; no device, events made real and never signalled
    CALL("nfp::Initialize", 0);
    CHECK(CALL("nfp::GetState", 0) == 1, "nfp state after Initialize");
    int32_t *count = ovp_alloc(16);
    *count = 5;
    CHECK((uint32_t)CALL("nfp::ListDevices", U(ovp_alloc(0x100)), U(count), 4) == NFP_R_DEVICE_NOT_FOUND && *count == 0,
          "nfp::ListDevices: %d devices", *count);
    uint8_t *ev = ovp_alloc(3 * 0x40), *handle = ovp_alloc(16);
    memset(ev, 0, 3 * 0x40);
    CHECK(CALL("nfp::AttachAvailabilityChangeEvent", U(ev)) == 0 && !signalled(U(ev)), "nfp availability event");
    CHECK((uint32_t)CALL("nfp::AttachActivateEvent", U(ev + 0x40), U(handle)) == NFP_R_DEVICE_NOT_FOUND &&
          (uint32_t)CALL("nfp::AttachDeactivateEvent", U(ev + 0x80), U(handle)) == NFP_R_DEVICE_NOT_FOUND &&
          !signalled(U(ev + 0x40)) && !signalled(U(ev + 0x80)), "nfp device events");
    CALL("nfp::Finalize", 0);
    CHECK(CALL("nfp::GetState", 0) == 0, "nfp state after Finalize");

    // oe: no message waiting, the event real; 1920x1080 and a change event that never fires
    uint32_t *msg = ovp_alloc(16);
    while (CALL("oe::TryPopNotificationMessage", U(msg)) & 1) {}   // drain what the run queued (focus, mode)
    CHECK(!(CALL("oe::TryPopNotificationMessage", U(msg)) & 1), "oe: a message after the queue was drained");
    uint64_t mev = CALL("oe::GetNotificationMessageEvent", 0);
    CHECK(mev && CALL("oe::GetNotificationMessageEvent", 0) == mev, "oe message event %#llx", (unsigned long long)mev);
    int32_t *wh = ovp_alloc(16);
    CALL("oe::GetDefaultDisplayResolution", U(wh), U(wh + 1));
    CHECK(wh[0] == 1920 && wh[1] == 1080, "default resolution %dx%d", wh[0], wh[1]);
    uint8_t *rev = ovp_alloc(0x40);
    memset(rev, 0, 0x40);
    CALL("oe::GetDefaultDisplayResolutionChangeEvent", U(rev));
    CHECK(!signalled(U(rev)), "the default resolution change event fired");

    // vi: the largest picture is the internal resolution's, live; a value of the kart game's list goes to the engine's
    // size at or above it (when the environment sets MTF_RESOLUTION, cfg_set changes nothing)
    static const struct { const char *set; uint32_t want; } res[] = {
        {"720", 0}, {"1080", 1}, {"540", 0}, {"900", 1}, {"2160", 3}, {"original", 3}};
    uint32_t *max = ovp_alloc(16);
    for (size_t i = 0; i < sizeof res / sizeof *res && !cfg_from_env("MTF_RESOLUTION"); i++) {
        cfg_set("MTF_RESOLUTION", res[i].set);
        *max = 77;
        CHECK(CALL("vi::QueryDisplayBufferMaxResolution", U(max), 0) == 0 && *max == res[i].want,
              "MTF_RESOLUTION=%s: largest picture %u, not %u", res[i].set, *max, res[i].want);
    }

    // account: no profile picture, size 0
    uint64_t *size = ovp_alloc(16);
    *size = 77;
    CHECK((uint32_t)CALL("account::LoadProfileImage", U(size), U(ovp_alloc(0x100)), 0x100, U(uid)) ==
              ACCOUNT_R_NO_IMAGE && *size == 0, "LoadProfileImage: size %llu", (unsigned long long)*size);
}

// ---- hid: one state is the newest of GetNpadStates; the Joy-Con overloads never connected
static void probe_tennis_hid(void) {
    uint32_t pid = ov_handheld() ? 0x20 : 0;
    CALL("hid.SetSupportedNpadStyleSet", 3);
    CHECK((uint32_t)CALL("hid::GetSupportedNpadStyleSet", 0) == 3, "GetSupportedNpadStyleSet");
    static const char *const one[] = {"hid::GetNpadState(FullKey)", "hid::GetNpadState(Handheld)",
                                      "hid::GetNpadState(JoyDual)", "hid::GetNpadState(JoyLeft)",
                                      "hid::GetNpadState(JoyRight)"};
    static const char *const many[] = {"hid.GetNpadStates.FullKey", "hid.GetNpadStates.Handheld",
                                       "hid.GetNpadStates.JoyDual", "hid.GetNpadStates.JoyLeft",
                                       "hid.GetNpadStates.JoyRight"};
    uint8_t *st = ovp_alloc(2 * 40);
    uint32_t *id = ovp_alloc(16);
    *id = pid;
    // connected as GetNpadStyleSet says: full key (bit 0) or handheld (bit 1); the probes before may have left player 1
    // without a controller
    uint32_t style = (uint32_t)CALL("hid.GetNpadStyleSet", U(id));
    for (int i = 0; i < 5; i++) {
        uint32_t a1, a2;
        memset(st, 0x55, 2 * 40);
        CALL(one[i], U(st), U(id));
        CHECK((int32_t)CALL(many[i], U(st + 40), 1, U(id)) == 1, "%s", many[i]);
        memcpy(&a1, st + 32, 4), memcpy(&a2, st + 40 + 32, 4);
        CHECK((a1 & 1) == (a2 & 1), "%s: connected %u, GetNpadStates %u", one[i], a1 & 1, a2 & 1);
        CHECK((a1 & 1) == (i < 2 ? (style >> i) & 1 : 0), "%s: connected %u with style set %#x", one[i], a1 & 1, style);
    }
    uint32_t *col = ovp_alloc(32);
    memset(col, 0, 32);
    CHECK(CALL("hid::GetNpadControllerColor", U(col), U(id)) == 0 &&
          CALL("hid::GetNpadControllerColor(right)", U(col + 2), U(col + 4), U(id)) == 0, "controller colours");
    CHECK(col[0] == 0xff2d2d2du && col[1] == 0xffe6e6e6u && col[2] == col[0] && col[3] == col[1] && col[4] == col[0] &&
          col[5] == col[1], "controller colours %08x %08x", col[0], col[1]);
}

// ---- the network clock task as Tennis drives it: the SDK's constructor, Initialize (its own event, here), the
// finish event, StartTask signals it, the destructor gives the event back
static void probe_tennis_clock_task(void) {
    Cpu *gc = ovp_cpu();
    uint64_t task = U(ovp_alloc(0x400));
    memset((void *)(uintptr_t)task, 0, 0x400);
    rt_call(gc, sdk("_ZN2nn4time39AsyncEnsureNetworkClockAvailabilityTaskC1Ev"), 1, task);
    CALL("time::AsyncEnsureNetworkClockAvailabilityTask::Initialize", task, 0);
    uint64_t ev = CALL("time::AsyncEnsureNetworkClockAvailabilityTask::GetFinishEvent", task);
    int before = ev ? signalled(ev) : -1;
    uint32_t started = (uint32_t)CALL("time::AsyncEnsureNetworkClockAvailabilityTask::StartTask", task);
    int after = ev ? signalled(ev) : -1;
    CHECK(ev && before == 0 && started == 0 && after == 1, "clock task: finish event %#llx %d -> %d, StartTask %#x",
          (unsigned long long)ev, before, after, started);
    CHECK(CALL("time::AsyncEnsureNetworkClockAvailabilityTask::GetResult", task) == 0, "clock task result");
    CALL("time::AsyncEnsureNetworkClockAvailabilityTask::~AsyncEnsureNetworkClockAvailabilityTask", task);
    CHECK(!*(uint8_t *)(uintptr_t)(task + 0x90), "clock task: still initialized after its destructor");   // ov_time2.c
    printf("tennis: clock task finished at once on its own event, given back by the destructor\n");
}

void probe_tennis_services(void) {
    probe_tennis_table();
    probe_tennis_outputs();
    probe_tennis_hid();
    probe_tennis_clock_task();
}
