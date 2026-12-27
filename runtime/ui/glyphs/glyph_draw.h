// Drawing the button icons (ui/glyphs/glyph_draw.c), for the game's glyph sheet (ui/glyphs/glyphs.c) and our own menus.
#pragma once
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { GLYPH_CELL_MAX = 132 };
enum { GLYPH_UP = 1, GLYPH_DOWN = 2, GLYPH_LEFT = 4, GLYPH_RIGHT = 8 };
enum { GLYPH_PS_CROSS, GLYPH_PS_CIRCLE, GLYPH_PS_SQUARE, GLYPH_PS_TRIANGLE };

// Coverage 0..1 of a size x size cell, y down: the button's body and the symbol on it; apart from them, the sign between
// two buttons and the filled button of a diamond (has_lit: there is one). keycap: glyphs.c's, a diamond drawn as a button.
enum { GLYPH_TEXELS = GLYPH_CELL_MAX * GLYPH_CELL_MAX };
typedef struct {
    int size, has_lit, keycap;
    float body[GLYPH_TEXELS], mark[GLYPH_TEXELS], sign[GLYPH_TEXELS], lit[GLYPH_TEXELS];
} GlyphCanvas;
typedef struct { float cx, cy, s, w; } GlyphBox;   // where the icon goes: centre, height and width

void glyph_font_set(const unsigned char *ttf);   // the font of the labels (Roboto); before the first drawing
void glyph_round(GlyphCanvas *c, GlyphBox b, const char *label);       // Xbox face buttons, stick presses
void glyph_circle(GlyphCanvas *c, float cx, float cy, float r, float ring_w);   // filled, or a ring ring_w thick
void glyph_tab(GlyphCanvas *c, GlyphBox b, const char *label);         // shoulders, triggers
void glyph_ps_face(GlyphCanvas *c, GlyphBox b, int face);              // GLYPH_PS_*
void glyph_menu_button(GlyphCanvas *c, GlyphBox b, int start, int ps); // Menu / View, Options / Create
void glyph_dpad(GlyphCanvas *c, GlyphBox b, int dirs);                 // GLYPH_UP... marked with arrows
void glyph_keycap(GlyphCanvas *c, GlyphBox b, const char *label, int dirs);   // label NULL: arrows for dirs
void glyph_mouse(GlyphCanvas *c, GlyphBox b, int button);              // 1 left, 2 middle, 3 right, 4/5 side, 0 none
void glyph_lit(GlyphCanvas *c, float cx, float cy, float r);           // the filled button of a diamond
void glyph_sign(GlyphCanvas *c, float cx, float cy, float r, int slash);   // the + or / between two buttons

#ifdef __cplusplus
}
#endif
