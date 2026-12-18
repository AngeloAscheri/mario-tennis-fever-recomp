// The rows of version.h. 1.0.0's are the addresses the runtime had before there was a second version; 1.8.0's were
// found in its executable (11/11/2026) by the same features the 1.0.0 comments describe:
// - nvn_ret: main+0xdd07c8 is the first of the two nvnBootstrapLoader calls in the graphics bring-up (main+0xdd0720,
//   after nv::InitializeGraphics and nn::vi::GetDisplayVsyncEvent, as 1.0.0's main+0xcf39b4).
// - zstd: recomp/patches-mtf-180.txt says how each function was found.
// - sdk: tools/gpu/nvn2_procs.py locate(), checked by disassembly.
// - the menu focus probe (13/11/2026): ui_focus_fn has 1.0.0's shape (copies 16 bytes of x1 to this+0x3d0, tail
//   call to a twin of main+0xce8620).
// The fields of Mario Kart World's features mtf-recomp dropped (its frame rate, race scene, ultrawide, render
// buffers, seed and display size) went with them; mkw-recomp's version.c keeps how each was found.
#include <string.h>

#include "version.h"
#include "host.h"

static const RtVersion versions[] = {
    {
        .number = 100,
        .display = "1.0.0",
        .nvn_ret = 0xcf3a60,
        .zstd_multiframe = 0x407e00,
        .zstd_stream = 0x6532b4,
        .ui_focus_fn = 0xce8564,
        .sdk_name_pool = 0xb74c26,
        .sdk_name_offsets = 0xb79b90,
        .sdk_pointers = 0xd95168,
        .sdk_last_index = 0x2b9,
        .inits = {{"main", 2866}, {"subsdk0", 4}, {"sdk", 86}},
    },
    {
        .number = 180,
        .display = "1.8.0",
        .nvn_ret = 0xdd07cc,
        .zstd_multiframe = 0xe2280,
        .zstd_stream = 0xdeca0,
        .ui_focus_fn = 0x7fd810,
        .sdk_name_pool = 0xc26452,
        .sdk_name_offsets = 0xc2b870,
        .sdk_pointers = 0xe45aa8,
        .sdk_last_index = 0x2da,
        .inits = {{"main", 2960}, {"subsdk0", 0}, {"subsdk1", 4}, {"sdk", 88}},
    },
    // mtf-recomp: Mario Tennis Fever. Every MKW address stays 0 (its feature is off) until found in this game; the
    // engine `basic` is the NRO nxboot loads with nn::ro::LoadModule (tools/unpack_engine.py). 24/11/2026.
    {
        .number = 1,   // the base game (title version 0; 0 would read as unset)
        .display = "base",
        .nvn_module = "basic",   // nvn_ret not measured yet: --boot names the address it sees
        .inits = {{"main", 7}, {"basic", 197}, {"sdk", 91}},
        .ro_module = "basic",
    },
    {
        .number = 327680,
        .display = "327680",
        .nvn_module = "basic",
        .nvn_ret = 0x2895c,   // the engine's first nvnBootstrapLoader("nvnDeviceGetProcAddress"), bl at basic+0x28958
        .inits = {{"main", 7}, {"basic", 197}, {"sdk", 91}},
        .ro_module = "basic",
    },
};

const RtVersion *rt_version(void) {
    static const RtVersion *cur;
    if (cur) return cur;
    int v = rt_game()->version;
    for (size_t i = 0; i < sizeof versions / sizeof *versions; i++)
        if (versions[i].number == v) return cur = &versions[i];
    rt_fatal("version: the game code is for game version %d, which this runtime has no addresses for", v);
}

uint64_t rt_main_addr(uint64_t off) {
    if (!off) return 0;
    for (int i = 0; i < ldr_count(); i++)
        if (!strcmp(ldr_module(i)->name, "main")) return ldr_module(i)->base + off;
    rt_fatal("version: main is not loaded");
}
