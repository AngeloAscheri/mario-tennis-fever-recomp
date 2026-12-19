// The rows of version.h: the game versions of Mario Tennis Fever the port knows. mkw-recomp's version.c holds Mario
// Kart World's rows (1.0.0, 1.8.0) and how each of their addresses was found.
// - sdk: tools/gpu/nvn2_procs.py locate(), the same table docs/research.md found by hand (BufferGetAddress
//   sdk+0x5c2da0 through it); 726 procs.
#include <string.h>

#include "version.h"
#include "host.h"

static const RtVersion versions[] = {
    // Mario Tennis Fever. Every other address stays 0 (its feature is off) until found in this game; the engine
    // `basic` is the NRO nxboot loads with nn::ro::LoadModule (tools/unpack_engine.py). 24/11/2026. Both versions
    // share one sdk build (32a9ac14): its NVN2 proc table by tools/gpu/nvn2_procs.py (18/12/2026).
    {
        .number = 1,   // the base game (title version 0; 0 would read as unset)
        .display = "base",
        .nvn_module = "basic",   // nvn_ret not measured yet: --boot names the address it sees
        .frame_fn = 0xb2d840,    // called from basic+0x1186b84 (recomp/patches-mtf-base.txt, set frame)
        .sdk_name_pool = 0xb9a5aa,
        .sdk_name_offsets = 0xb9f90c,
        .sdk_pointers = 0xe056e0,
        .sdk_last_index = 0x2d5,
        .inits = {{"main", 7}, {"basic", 197}, {"sdk", 91}},
        .ro_module = "basic",
    },
    {
        .number = 327680,
        .display = "327680",
        .nvn_module = "basic",
        .nvn_ret = 0x2895c,   // the engine's first nvnBootstrapLoader("nvnDeviceGetProcAddress"), bl at basic+0x28958
        .frame_fn = 0xb6c240,   // called from basic+0x11fa804 (recomp/patches-mtf-327680.txt, set frame)
        .sdk_name_pool = 0xb9a5aa,
        .sdk_name_offsets = 0xb9f90c,
        .sdk_pointers = 0xe056e0,
        .sdk_last_index = 0x2d5,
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

// The game version's name for the menus ("base", "327680"), without rt_version's fatal stop: "unknown" for a version
// this runtime has no row for (the menu shows it, the game would not have started).
const char *rt_version_name(void) {
    int v = rt_game()->version;
    for (size_t i = 0; i < sizeof versions / sizeof *versions; i++)
        if (versions[i].number == v) return versions[i].display;
    return "unknown";
}

uint64_t rt_module_addr(const char *module, uint64_t off) {
    if (!off) return 0;
    for (int i = 0; i < ldr_count(); i++)
        if (!strcmp(ldr_module(i)->name, module)) return ldr_module(i)->base + off;
    return 0;
}

uint64_t rt_main_addr(uint64_t off) {
    if (!off) return 0;
    for (int i = 0; i < ldr_count(); i++)
        if (!strcmp(ldr_module(i)->name, "main")) return ldr_module(i)->base + off;
    rt_fatal("version: main is not loaded");
}
