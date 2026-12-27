// The game's button icons, redrawn for the device in use (ui/glyphs/glyphs.c the pictures, glyph_text.c the texts).
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// A texture's level 0, as uploaded: format (NVN), w x h texels, its linear rows of texels or 4x4 blocks `row` bytes
// apart in lin. When it is one of the game's button icons, it is replaced by the icon for the device in use; returns 1
// when it is one (whether or not it changed it), so the caller can upload it again when glyphs_generation changes. Any
// thread.
int glyphs_apply(uint64_t addr, int format, uint32_t w, uint32_t h, uint8_t *lin, uint32_t row);

// The icons in effect: MTF_BUTTON_ICONS, or with "auto" the device used last (input_last_device) and the controller's
// labels. Any thread.
enum { GLYPHS_NINTENDO, GLYPHS_XBOX, GLYPHS_PLAYSTATION, GLYPHS_KEYBOARD };
int glyphs_kind(void);

// Changes whenever the icons to draw change (device, controller, bindings, setting); polled by the upload path.
uint32_t glyphs_generation(void);

// The icons of the game's texts, by the code point the console's extension font has them at (glyph_text.c). text_differs:
// the icons in effect are not the font's own for this one. text_draw: draws it as coverage 0..top into w x h bytes,
// `row` apart, y down; 0 when it stays as the font has it.
int glyphs_text_differs(uint32_t code);
int glyphs_text_draw(uint32_t code, uint8_t *px, int w, int h, int row, int top);

int probe_glyphs(const char *dir);   // --probe-glyphs: every icon for every device, checked; saved as pictures in dir (MTF_GLYPH_DUMP), NULL: not

#ifdef __cplusplus
}
#endif
