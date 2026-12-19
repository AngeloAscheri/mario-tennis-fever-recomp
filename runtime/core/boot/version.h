// The fixed addresses of each game version the port knows: one row per executable, chosen by RtGame.version (the
// number recomp/versions.py gives the dump the game code was generated from). Every guest address the runtime reads
// or calls by number lives here, so a new version is one more row and the code that uses them stays the same.
// A field at 0 is not known for that version: the feature that needs it is off, with a log line, never a guess.
#pragma once
#include <stdint.h>

#include "gamelib.h"

typedef struct { const char *name; uint64_t entries; } RtInitCount;

typedef struct {
    int number;                // RtGame.version: 1 (the base game), 327680
    const char *display;       // as the port names it: "base", "327680"
    // main offsets (nvn_ret: nvn_module's)
    uint64_t nvn_ret;          // return address of the first nvnBootstrapLoader call (boot.c checkpoint)
    uint64_t zstd_multiframe;  // ZSTD_decompressMultiFrame (ov_zstd.c, patch set zstd)
    uint64_t zstd_stream;      // the loads' stream function (stream, src, size, ddict)
    uint64_t ui_focus_fn;      // a menu button taking the cursor (seqwatch.c, MTF_UI_FOCUS)
    uint64_t frame_fn;         // mtf-recomp: the engine's per-frame function, a basic offset (game.c host_frame, set frame)
    // sdk offsets: the NVN2 driver's proc table (tools/gpu/nvn2_procs.py TABLES, the same rows)
    uint64_t sdk_name_pool, sdk_name_offsets, sdk_pointers;
    int sdk_last_index;
    // DT_INIT_ARRAYSZ / 8 of each module, in load order (boot.c): a different count is a different build
    RtInitCount inits[RT_MAX_MODULES];
    // mtf-recomp: a module the game loads itself with nn::ro::LoadModule (Mario Tennis Fever's engine, "basic"): the
    // loader maps and links it at boot with the others, but its DT_INIT runs when the game loads it (ov_mtf.c)
    const char *ro_module;
    const char *nvn_module;    // mtf-recomp: the module nvn_ret is an offset of; NULL: main
} RtVersion;

const RtVersion *rt_version(void);                 // the row of the game code in use; fatal for a version not listed
const char *rt_version_name(void);                // its display name for the menus, "unknown" when not listed
uint64_t rt_main_addr(uint64_t main_offset);       // main's base + offset, 0 for an offset of 0
uint64_t rt_module_addr(const char *module, uint64_t offset);   // the same for a module by name, 0 if not loaded
