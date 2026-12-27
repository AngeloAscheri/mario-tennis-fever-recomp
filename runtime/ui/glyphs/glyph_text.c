// The button icons of the game's texts for the device in use (the pictures: glyphs.c).
//
// A text names a button by an id; the engine turns it into a code point of the console's extension font (basic+0x11ca0e0
// in 327680) as it lays the text out, and draws it as any character: nn::fontll makes its bitmap once, and a glyph cache
// on the GPU keeps it by its code point. So another bitmap for the same code point would show only once the cache forgets
// the first, and what changes here is the code point: each set of icons (device and bindings) has a range of its own in
// the private use area, a copy of the font's button range. The engine's two calls of its function go through
// host_button_code (patch set button_codes, recomp/patches-mtf-*.txt), and nn::fontll's answers about a code of those
// ranges are the ones for the font's own icon, so its size and spacing hold, with the bitmap drawn over. A text on screen
// when the device changes keeps its icons until the game lays it out again.
#include <stdlib.h>
#include <string.h>

#include "glyphs.h"
#include "host.h"
#include "platform/platform.h"
#include "version.h"

// The font's buttons are at U+E0A0-E15F; the copies at U+E200 on, below the characters of our Hindi texts (U+F100)
enum { FONT_FIRST = 0xE0A0, SPAN = 0xC0, COPY_FIRST = 0xE200, SETS = 16 };
enum { HOST_BUTTON_CODE = 0xfd0 };   // in the patch page

static uint32_t font_code(uint32_t code) {
    return code >= COPY_FIRST && code < COPY_FIRST + SETS * SPAN ? FONT_FIRST + (code - COPY_FIRST) % SPAN : code;
}

// The range of the icons in effect: the one they had before, or the next, over the oldest
static uint32_t set_of(uint32_t gen) {
    static PlatMutex lock = PLAT_MUTEX_INIT;
    static uint32_t gens[SETS], n;
    plat_mutex_lock(&lock);
    uint32_t i = 0, have = n < SETS ? n : SETS;
    while (i < have && gens[i] != gen) i++;
    if (i == have) i = n++ % SETS, gens[i] = gen;
    plat_mutex_unlock(&lock);
    return i;
}

// u32 code(u32 id, u32 style), after the engine's own. The function has no symbol: its call was `bl` to a fixed place,
// known by the version (version.h).
static void host_button_code(Cpu *c) {
    uint32_t code = (uint32_t)rt_call(c, rt_engine_addr(rt_version()->button_code_fn), 2, c->x[0], c->x[1]);
    if (code >= FONT_FIRST && code < FONT_FIRST + SPAN && glyphs_text_differs(code))
        code = COPY_FIRST + set_of(glyphs_generation()) * SPAN + (code - FONT_FIRST);
    ret_x(c, code);
}

void glyph_text_hosts(uint64_t page) { rt_register_host(page + HOST_BUTTON_CODE, host_button_code); }

// ---- nn::fontll::ScalableFontEngine
static void obs_exist(Cpu *c) {   // CheckGlyphExist(code)
    c->x[1] = font_code((uint32_t)c->x[1]);
    ret_x(c, rt_original(c));
}
static void obs_advance(Cpu *c) {   // GetAdvance(short *, short *, int *, int *, code, u16)
    c->x[5] = font_code((uint32_t)c->x[5]);
    ret_x(c, rt_original(c));
}
static void obs_kerning(Cpu *c) {   // GetKerning(int *, int *, code, code)
    c->x[3] = font_code((uint32_t)c->x[3]), c->x[4] = font_code((uint32_t)c->x[4]);
    ret_x(c, rt_original(c));
}

// What AcquireGlyphmap returns (measured 27/12/2026): i16 width, height and bytes per row at 0x1c, 0x1e and 0x20, u16
// bits per texel at 0x24, the bitmap from 0x28, y down. The engine may keep it and hand it out again for the font's own
// code, so a bitmap drawn over gets its bytes back when the caller releases it.
enum { MAP_W = 0x1c, MAP_H = 0x1e, MAP_ROW = 0x20, MAP_BITS = 0x24, MAP_PX = 0x28, HELD = 32 };
static struct { uint64_t map; uint8_t *was; size_t n; } held[HELD];
static PlatMutex held_lock = PLAT_MUTEX_INIT;

static void obs_glyphmap(Cpu *c) {   // AcquireGlyphmap(code, u16)
    uint32_t code = (uint32_t)c->x[1], font = font_code(code);
    c->x[1] = font;
    uint64_t map = rt_original(c);
    ret_x(c, map);
    if (code == font || !map) return;
    int w = LD16(map + MAP_W), h = LD16(map + MAP_H), row = LD16(map + MAP_ROW);
    if (LD16(map + MAP_BITS) != 8 || row < w || !h) return;
    uint8_t *px = (uint8_t *)(uintptr_t)(map + MAP_PX);
    size_t n = (size_t)row * (size_t)h;
    int top = 0;   // full coverage in this bitmap
    for (size_t i = 0; i < n; i++) if (px[i] > top) top = px[i];
    uint8_t *was = malloc(n);
    if (!was) return;
    memcpy(was, px, n);
    plat_mutex_lock(&held_lock);
    int k = 0;
    while (k < HELD && held[k].map && held[k].map != map) k++;
    if (k < HELD && !held[k].map && glyphs_text_draw(font, px, w, h, row, top)) {
        held[k].map = map, held[k].was = was, held[k].n = n;
        was = NULL;
    }
    plat_mutex_unlock(&held_lock);
    free(was);
}
static void obs_release(Cpu *c) {   // ReleasesGlyph(void *)
    uint64_t map = c->x[1];
    plat_mutex_lock(&held_lock);
    for (int k = 0; map && k < HELD; k++)
        if (held[k].map == map) {
            memcpy((void *)(uintptr_t)(map + MAP_PX), held[k].was, held[k].n);
            free(held[k].was);
            held[k].map = 0;
        }
    plat_mutex_unlock(&held_lock);
    ret_x(c, rt_original(c));
}

HOST_OBSERVER("_ZN2nn6fontll18ScalableFontEngine15CheckGlyphExistEj", obs_exist);
HOST_OBSERVER("_ZN2nn6fontll18ScalableFontEngine10GetAdvanceEPsS2_PiS3_jt", obs_advance);
HOST_OBSERVER("_ZN2nn6fontll18ScalableFontEngine10GetKerningEPiS2_jj", obs_kerning);
HOST_OBSERVER("_ZN2nn6fontll18ScalableFontEngine15AcquireGlyphmapEjt", obs_glyphmap);
HOST_OBSERVER("_ZN2nn6fontll18ScalableFontEngine13ReleasesGlyphEPv", obs_release);
