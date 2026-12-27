// The game's button icons for the device in use (glyphs.h).
//
// Mario Tennis Fever draws its buttons two ways: as textures of their own (layout/sys_padicon.narc and a few more
// layouts: icon_a, nx_a, red_icon_zl, lstick_up...) and as characters of its texts (glyph_text.c). They show a Switch
// controller; here each is drawn again as the button or key that does the same on the device in use. An upload has no
// name, so a texture is known by the hash of its first level, from the table tools/analysis/button_icons.py makes
// (icon_table.h). It is uploaded again when the device or the bindings change (glyphs_generation, vk_tex_upload.c).
//
// The game names the face buttons by their place, not only by their letter: nx_a is the diamond of four with the right
// one filled, and the serve is "the right one". So the default layout (input_map.h) keeps every button in its place on
// any controller, and what changes is the label: the game's A is the button marked B on an Xbox pad, the circle on a
// PlayStation one.
//
// The idea of redrawing the game's icons is SavageWindRecomp's runtime/nvn/glyphs.c
// (https://github.com/Revivedx/SavageWindRecomp, branch exp/recorder, MIT), by way of mkw-recomp, whose icons are one
// sheet; the shapes are its (ui/glyphs/glyph_draw.c). Nothing of Nintendo's ships: the icons are drawn here, their
// labels set in Roboto.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cfg.h"
#include "glyphs.h"
#include "input.h"
#include "input_map.h"
#include "platform/platform.h"
#include "ui/glyphs/glyph_draw.h"

void rt_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
const unsigned char *menu_look_font_data(void);   // ui/menu/menu_look.cpp: the embedded Roboto
void bc7enc_c_fast_block(void *out16, const void *rgba64);

// ---- the icons (icon_table.h)
typedef enum { IF_BC4, IF_BC5, IF_BC3, IF_BC7, IF_RGBA8 } IconFormat;
// What an icon shows, with its argument: one button (B_*), the bare sign of + or -, the diamond with some faces filled
// (FACE_*), "L + R", "- / +", a stick with the directions it is moved in (GLYPH_UP...), and the picture of the controller.
typedef enum { I_BUTTON, I_BARE, I_FACE, I_PAIR_LR, I_PAIR_PM, I_STICK_L, I_STICK_R, I_PICTURE } IconKind;
enum { FACE_A = 1, FACE_B = 2, FACE_X = 4, FACE_Y = 8 };
// How it is painted. FILL: coverage, the symbol cut out; RING: coverage, the outline and the symbol; WHITE: white with
// a soft shadow, the symbol cut out; RED: red with a white symbol and the shadow; TAB: two channels, green the fill, red
// everything but the black outline.
typedef enum { IS_FILL, IS_RING, IS_WHITE, IS_RED, IS_TAB } IconStyle;
typedef struct {
    uint64_t hash;
    uint8_t format;
    uint16_t w, h;
    uint8_t kind, arg, style;
    uint16_t box[4];   // x0 y0 x1 y1 of its drawing
} Icon;
#include "ui/glyphs/icon_table.h"
enum { NICONS = sizeof k_icons / sizeof *k_icons };

static int icon_format(int nvn) {
    switch (nvn) {
    case 0x49: return IF_BC4;
    case 0x4B: return IF_BC5;
    case 0x44: case 0x48: return IF_BC3;
    case 0x4D: case 0x4E: return IF_BC7;
    case 0x25: case 0x38: return IF_RGBA8;
    default: return -1;
    }
}

// ---- which icons
int glyphs_kind(void) {
    const char *s = cfg_value("MTF_BUTTON_ICONS");
    if (!strcmp(s, "nintendo")) return GLYPHS_NINTENDO;
    if (!strcmp(s, "xbox")) return GLYPHS_XBOX;
    if (!strcmp(s, "playstation")) return GLYPHS_PLAYSTATION;
    if (!strcmp(s, "keyboard")) return GLYPHS_KEYBOARD;
    if (input_last_device() == INPUT_DEVICE_KEYBOARD) return GLYPHS_KEYBOARD;
    int south = input_pad_label(PAD_SOUTH), east = input_pad_label(PAD_EAST);
    if (south == PAD_LABEL_CROSS) return GLYPHS_PLAYSTATION;
    if (east == PAD_LABEL_A) return GLYPHS_NINTENDO;
    return GLYPHS_XBOX;
}

// The gamepad button bound to action, PAD_NONE when none; and the first key
static int pad_of(const InputMap *m, int action) {
    int layout = input_pad_layout();
    if (layout < 0) layout = input_pad_layout_pick(cfg_value("MTF_PAD_LAYOUT"));
    for (int i = 0; i < m->npads[layout]; i++)
        if (m->pads[layout][i].action == action) return m->pads[layout][i].pad;
    return PAD_NONE;
}

static int key_of(const InputMap *m, int action) {
    for (int i = 0; i < m->nkeys; i++)
        if (m->keys[i].action == action) return m->keys[i].key;
    return KEY_NONE;
}

uint32_t glyphs_generation(void) {
    int kind = glyphs_kind();
    InputMap m;
    input_map_snapshot(&m);
    uint32_t h = (2166136261u ^ (uint32_t)kind) * 16777619u;
    for (int a = 0; a < ACTION_COUNT; a++)
        h = (h ^ (uint32_t)(kind == GLYPHS_KEYBOARD ? key_of(&m, a) : pad_of(&m, a))) * 16777619u;
    return h;
}

// The controller button that is `action` on a Switch controller, as the game's own icons show it
static int switch_pad(int action) {
    switch (action) {
    case B_A: return PAD_EAST;
    case B_B: return PAD_SOUTH;
    case B_X: return PAD_NORTH;
    case B_Y: return PAD_WEST;
    case B_L: return PAD_L;
    case B_R: return PAD_R;
    case B_ZL: return PAD_ZL;
    case B_ZR: return PAD_ZR;
    case B_PLUS: return PAD_START;
    case B_MINUS: return PAD_BACK;
    case B_STICK_L: return PAD_LSTICK;
    case B_STICK_R: return PAD_RSTICK;
    default: return PAD_NONE;
    }
}

static const int k_face_action[4] = {B_A, B_B, B_X, B_Y};   // FACE_A, B, X, Y order

// The game's own icon is right as it is: a stick or, on a controller with Switch labels, a button in its own place
static int keeps(int kind, int arg, int dev, const InputMap *m) {
    if (dev == GLYPHS_KEYBOARD) return 0;
    if (kind == I_STICK_L || kind == I_STICK_R) return 1;   // every controller has them, L and R
    if (kind == I_FACE) {   // the diamond says a place, whatever the labels
        for (int i = 0; i < 4; i++)
            if (arg >> i & 1 && pad_of(m, k_face_action[i]) != switch_pad(k_face_action[i])) return 0;
        return 1;
    }
    if (dev != GLYPHS_NINTENDO) return 0;
    static const int faces[] = {B_A, B_B, B_X, B_Y}, lr[] = {B_L, B_R}, pm[] = {B_MINUS, B_PLUS};
    const int *a = &arg, *set = kind == I_PAIR_LR ? lr : kind == I_PAIR_PM ? pm : kind == I_PICTURE ? faces : a;
    int n = kind == I_PAIR_LR || kind == I_PAIR_PM ? 2 : kind == I_PICTURE ? 4 : 1;
    for (int i = 0; i < n; i++)
        if (pad_of(m, set[i]) != switch_pad(set[i])) return 0;
    return 1;
}

// ---- icons
// A key's short label; NULL for an arrow key (*dir set) or a mouse button (*mouse set)
static const char *key_label(int key, int *dir, int *mouse, char buf[16]) {
    *dir = *mouse = 0;
    if (key >= KEY_A && key <= KEY_Z) return buf[0] = (char)('A' + key - KEY_A), buf[1] = 0, buf;
    if (key >= KEY_0 && key <= KEY_9) return buf[0] = (char)('0' + key - KEY_0), buf[1] = 0, buf;
    if (key >= KEY_MOUSE_L && key <= KEY_MOUSE_X2) {
        static const int b[] = {1, 3, 2, 4, 5};
        *mouse = b[key - KEY_MOUSE_L];
        return NULL;
    }
    switch (key) {
    case KEY_UP: *dir = GLYPH_UP; return NULL;
    case KEY_DOWN: *dir = GLYPH_DOWN; return NULL;
    case KEY_LEFT: *dir = GLYPH_LEFT; return NULL;
    case KEY_RIGHT: *dir = GLYPH_RIGHT; return NULL;
    case KEY_SPACE: return "Space";
    case KEY_TAB: return "Tab";
    case KEY_LSHIFT: case KEY_RSHIFT: return "Shift";
    case KEY_LCTRL: case KEY_RCTRL: return "Ctrl";
    case KEY_LALT: return "Alt";
    case KEY_ENTER: return "Enter";
    case KEY_BACKSPACE: return "Bksp";
    case KEY_CAPSLOCK: return "Caps";
    case KEY_INSERT: return "Ins";
    case KEY_DELETE: return "Del";
    case KEY_HOME: return "Home";
    case KEY_END: return "End";
    case KEY_PAGEUP: return "PgUp";
    case KEY_PAGEDOWN: return "PgDn";
    default: break;
    }
    if (key >= KEY_F2 && key <= KEY_F12) {
        static const int f[] = {2, 3, 4, 5, 6, 7, 9, 12};
        snprintf(buf, 16, "F%d", f[key - KEY_F2]);
        return buf;
    }
    if (key >= KEY_NUM0 && key <= KEY_NUM9) {
        snprintf(buf, 16, "Num%d", key - KEY_NUM0);
        return buf;
    }
    uint32_t ch = input_key_char(key);   // punctuation, in the keyboard layout in use
    if (ch > 0x20 && ch < 0x7f) return buf[0] = (char)ch, buf[1] = 0, buf;
    return key == KEY_NONE ? "-" : "?";
}

static void key_icon(GlyphCanvas *c, GlyphBox b, int key) {
    int dir, mouse;
    char buf[16];
    const char *l = key_label(key, &dir, &mouse, buf);
    if (mouse) glyph_mouse(c, b, mouse);
    else glyph_keycap(c, b, l, dir);
}

// A controller button as `dev` labels it (pad: input_map.h PAD_*)
static void pad_icon(GlyphCanvas *c, GlyphBox b, int pad, int dev) {
    static const char *const face[2][4] = {{"A", "B", "X", "Y"}, {"B", "A", "Y", "X"}};   // south, east, west, north
    static const int psface[] = {GLYPH_PS_CROSS, GLYPH_PS_CIRCLE, GLYPH_PS_SQUARE, GLYPH_PS_TRIANGLE};
    static const char *const names[3][6] = {
        {"L", "R", "ZL", "ZR", "L", "R"}, {"LB", "RB", "LT", "RT", "LS", "RS"}, {"L1", "R1", "L2", "R2", "L3", "R3"}};
    int ps = dev == GLYPHS_PLAYSTATION, nin = dev == GLYPHS_NINTENDO;
    const char *const *n = names[nin ? 0 : ps ? 2 : 1];
    switch (pad) {
    case PAD_SOUTH: case PAD_EAST: case PAD_WEST: case PAD_NORTH:
        if (ps) glyph_ps_face(c, b, psface[pad - PAD_SOUTH]);
        else glyph_round(c, b, face[nin][pad - PAD_SOUTH]);
        return;
    case PAD_L: glyph_tab(c, b, n[0]); return;
    case PAD_R: glyph_tab(c, b, n[1]); return;
    case PAD_ZL: glyph_tab(c, b, n[2]); return;
    case PAD_ZR: glyph_tab(c, b, n[3]); return;
    case PAD_START: if (nin) glyph_round(c, b, "+"); else glyph_menu_button(c, b, 1, ps); return;
    case PAD_BACK: if (nin) glyph_round(c, b, "-"); else glyph_menu_button(c, b, 0, ps); return;
    case PAD_LSTICK: glyph_round(c, b, n[4]); return;
    case PAD_RSTICK: glyph_round(c, b, n[5]); return;
    case PAD_DPAD_UP: glyph_dpad(c, b, GLYPH_UP); return;
    case PAD_DPAD_DOWN: glyph_dpad(c, b, GLYPH_DOWN); return;
    case PAD_DPAD_LEFT: glyph_dpad(c, b, GLYPH_LEFT); return;
    case PAD_DPAD_RIGHT: glyph_dpad(c, b, GLYPH_RIGHT); return;
    default: glyph_tab(c, b, "-"); return;
    }
}

static void action_icon(GlyphCanvas *c, GlyphBox b, int action, int dev, const InputMap *m) {
    if (dev == GLYPHS_KEYBOARD) key_icon(c, b, key_of(m, action));
    else pad_icon(c, b, pad_of(m, action), dev);
}

// The face diamond with the buttons of `faces` (FACE_*) filled where they are on this controller, the others as rings;
// a face moved off the diamond (a remap) shows as its button instead
static void face_icon(GlyphCanvas *c, GlyphBox b, int faces, int dev, const InputMap *m) {
    int lit = 0;
    for (int i = 0; i < 4; i++) {
        if (!(faces >> i & 1)) continue;
        int pad = pad_of(m, k_face_action[i]);
        if (dev == GLYPHS_KEYBOARD || pad < PAD_SOUTH || pad > PAD_NORTH) {
            action_icon(c, b, k_face_action[i], dev, m);
            return;
        }
        lit |= 1 << (pad - PAD_SOUTH);
    }
    static const float pos[4][2] = {{0, 1}, {1, 0}, {-1, 0}, {0, -1}};   // south, east, west, north
    float r = b.s * 0.18f, d = b.s * 0.31f;
    for (int i = 0; i < 4; i++) {
        float x = b.cx + pos[i][0] * d, y = b.cy + pos[i][1] * d;
        glyph_circle(c, x, y, lit >> i & 1 ? r * 1.1f : r, lit >> i & 1 ? 0 : r * 0.2f);
        if (lit >> i & 1) glyph_lit(c, x, y, r * 0.85f);
    }
}

// The keys that move a stick in dirs, on one keycap: their letters ("WASD", "AD"), arrows when they are arrow keys
static void stick_keys(GlyphCanvas *c, GlyphBox b, int stick, int dirs, const InputMap *m) {
    static const int order[4] = {GLYPH_UP, GLYPH_LEFT, GLYPH_DOWN, GLYPH_RIGHT};
    static const int act[2][4] = {{B_SL_UP, B_SL_LEFT, B_SL_DOWN, B_SL_RIGHT}, {B_SR_UP, B_SR_LEFT, B_SR_DOWN, B_SR_RIGHT}};
    char s[5] = "";
    int n = 0, one = KEY_NONE;
    for (int i = 0; i < 4; i++) {
        if (!(dirs & order[i])) continue;
        int k = key_of(m, act[stick][i]);
        one = k;
        if (n >= 0 && k >= KEY_A && k <= KEY_Z) s[n++] = (char)('A' + k - KEY_A), s[n] = 0;
        else n = -1;
    }
    if (dirs && !(dirs & (dirs - 1))) key_icon(c, b, one);
    else glyph_keycap(c, b, n > 0 ? s : NULL, dirs);
}

// Draws what (kind, arg) is on `dev`; sign: the "+" or "/" of a pair, apart, as each style paints it its own way
static void draw(GlyphCanvas *c, GlyphBox b, int kind, int arg, int dev, const InputMap *m) {
    switch (kind) {
    case I_BUTTON: case I_BARE: action_icon(c, b, arg, dev, m); return;
    case I_FACE: face_icon(c, b, arg, dev, m); return;
    case I_STICK_L: stick_keys(c, b, 0, arg, m); return;
    case I_STICK_R: stick_keys(c, b, 1, arg, m); return;
    case I_PAIR_LR: case I_PAIR_PM: {
        GlyphBox one = {b.cx, b.cy, b.s, b.w * 0.36f};   // the game's: 40 texels each of 110, the sign between them
        if (kind == I_PAIR_PM) one.s = one.w;
        one.cx = b.cx - b.w / 2 + one.w / 2;
        action_icon(c, one, kind == I_PAIR_LR ? B_L : B_MINUS, dev, m);
        one.cx = b.cx + b.w / 2 - one.w / 2;
        action_icon(c, one, kind == I_PAIR_LR ? B_R : B_PLUS, dev, m);
        glyph_sign(c, b.cx, b.cy, b.w * 0.09f, kind == I_PAIR_PM);
        return;
    }
    default: return;
    }
}

// ---- painting: the canvas into w x h RGBA texels, or coverage in all four channels
static float at(const GlyphCanvas *c, const float *a, int x, int y) {
    return x < 0 || y < 0 || x >= c->size || y >= c->size ? 0 : a[y * c->size + x];
}
static uint8_t u8(float v) { return (uint8_t)lroundf(v < 0 ? 0 : v > 1 ? 255 : v * 255); }

// The body grown (o > 0) or shrunk (o < 0) by |o| texels
static float grown(const GlyphCanvas *c, int x, int y, int o) {
    int r = abs(o);
    float v = at(c, c->body, x, y);
    for (int dy = -r; dy <= r; dy++)
        for (int dx = -r; dx <= r; dx++) {
            if (dx * dx + dy * dy > r * r) continue;
            float s = at(c, c->body, x + dx, y + dy);
            v = o > 0 ? fmaxf(v, s) : fminf(v, s);
        }
    return v;
}

static float coverage(const GlyphCanvas *c, int kind, int style, int x, int y) {
    float body = at(c, c->body, x, y), mark = fminf(at(c, c->mark, x, y), body), sign = at(c, c->sign, x, y);
    if (kind == I_FACE && !c->keycap) return body;   // the filled one is all body
    if (kind == I_BARE) return mark;
    if (style == IS_RING) return fmaxf(fmaxf(body - grown(c, x, y, -5), mark), sign);
    return fmaxf(body * (1 - mark), sign);
}

static void paint(const GlyphCanvas *c, int kind, int style, uint8_t *px, int w, int h) {
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++, px += 4) {
            float cov = coverage(c, kind, style, x, y);
            if (style == IS_FILL || style == IS_RING) {
                px[0] = px[1] = px[2] = px[3] = u8(cov);
                continue;
            }
            float sign = at(c, c->sign, x, y), body = fmaxf(at(c, c->body, x, y), sign);
            if (style == IS_TAB) {   // the outline 5 texels wide around everything, black
                float edge = grown(c, x, y, 5);
                for (int dy = -5; dy <= 5 && edge < 1; dy++)
                    for (int dx = -5; dx <= 5; dx++)
                        if (dx * dx + dy * dy <= 25) edge = fmaxf(edge, at(c, c->sign, x + dx, y + dy));
                px[0] = u8(1 - edge + cov), px[1] = u8(cov), px[2] = 0, px[3] = 255;
                continue;
            }
            float near = 0;   // the shadow: the drawing's own mean over a small disk
            for (int dy = -3; dy <= 3; dy++)
                for (int dx = -3; dx <= 3; dx++) near += fmaxf(at(c, c->body, x + dx, y + dy), at(c, c->sign, x + dx, y + dy));
            float dark = 0.4f * near / 49, a, col[3] = {1, 1, 1};
            if (style == IS_WHITE) {
                a = cov + dark * (1 - cov);
                for (int k = 0; k < 3; k++) col[k] = a > 0 ? cov / a : 0;
            } else {
                static const float red[3] = {231 / 255.0f, 17 / 255.0f, 24 / 255.0f};
                float mark = fminf(at(c, c->mark, x, y), body), lit = at(c, c->lit, x, y);
                a = body + dark * (1 - body);
                for (int k = 0; k < 3; k++) {
                    // the diamond: black, the meant button red; a pair's sign black; else red with a white symbol
                    float v = kind == I_FACE && !c->keycap ? red[k] * lit
                            : (red[k] * (1 - mark) + mark) * (1 - sign);
                    col[k] = a > 0 ? v * body / a : 0;
                }
            }
            for (int k = 0; k < 3; k++) px[k] = u8(col[k]);
            px[3] = u8(a);
        }
}

// ---- BC blocks (BC7: third_party/bc7enc)
static void bc4_block(uint8_t *out, const uint8_t *px, int step) {   // 16 values, `step` bytes apart
    int lo = 255, hi = 0;
    for (int i = 0; i < 16; i++) {
        int v = px[i * step];
        if (v < lo) lo = v;
        if (v > hi) hi = v;
    }
    out[0] = (uint8_t)hi, out[1] = (uint8_t)lo;   // hi > lo: eight steps between them
    uint64_t bits = 0;
    for (int i = 0; hi > lo && i < 16; i++) {
        int s = ((px[i * step] - lo) * 7 * 2 + (hi - lo)) / (2 * (hi - lo));   // 0 at lo .. 7 at hi
        bits |= (uint64_t)(s == 7 ? 0 : s == 0 ? 1 : 8 - s) << (3 * i);
    }
    for (int i = 0; i < 6; i++) out[2 + i] = (uint8_t)(bits >> (8 * i));
}

static uint32_t to565(const uint8_t *p) { return (uint32_t)(p[0] * 31 + 127) / 255 << 11 | (uint32_t)(p[1] * 63 + 127) / 255 << 5 | (uint32_t)(p[2] * 31 + 127) / 255; }
static void bc1_palette(uint32_t a, uint32_t b, int pal[4][3]) {   // four colours, as BC3 always reads them
    uint32_t v[2] = {a, b};
    for (int i = 0; i < 2; i++) {
        int r = (int)(v[i] >> 11), g = (int)(v[i] >> 5 & 63), bl = (int)(v[i] & 31);
        pal[i][0] = r << 3 | r >> 2, pal[i][1] = g << 2 | g >> 4, pal[i][2] = bl << 3 | bl >> 2;
    }
    for (int k = 0; k < 3; k++) pal[2][k] = (2 * pal[0][k] + pal[1][k]) / 3, pal[3][k] = (pal[0][k] + 2 * pal[1][k]) / 3;
}

static void bc3_block(uint8_t *out, const uint8_t *px) {
    bc4_block(out, px + 3, 4);
    int a = 0, b = 0, best = -1;   // the two colours furthest apart among the visible texels
    for (int i = 0; i < 16; i++)
        for (int j = i; j < 16; j++) {
            if (!px[i * 4 + 3] || !px[j * 4 + 3]) continue;
            int d = 0;
            for (int k = 0; k < 3; k++) d += (px[i * 4 + k] - px[j * 4 + k]) * (px[i * 4 + k] - px[j * 4 + k]);
            if (d > best) best = d, a = i, b = j;
        }
    uint32_t ca = to565(px + a * 4), cb = to565(px + b * 4), bits = 0;
    int pal[4][3];
    bc1_palette(ca, cb, pal);
    for (int i = 0; i < 16; i++) {
        int bi = 0, bd = 1 << 30;
        for (int s = 0; s < 4; s++) {
            int d = 0;
            for (int k = 0; k < 3; k++) d += (px[i * 4 + k] - pal[s][k]) * (px[i * 4 + k] - pal[s][k]);
            if (d < bd) bd = d, bi = s;
        }
        bits |= (uint32_t)bi << (2 * i);
    }
    uint8_t *o = out + 8;
    o[0] = (uint8_t)ca, o[1] = (uint8_t)(ca >> 8), o[2] = (uint8_t)cb, o[3] = (uint8_t)(cb >> 8);
    for (int i = 0; i < 4; i++) o[4 + i] = (uint8_t)(bits >> (8 * i));
}

static void bc3_colour(const uint8_t *in, uint8_t *px) {   // the colour half only
    int pal[4][3];
    in += 8;
    bc1_palette(in[0] | (uint32_t)in[1] << 8, in[2] | (uint32_t)in[3] << 8, pal);
    for (int i = 0; i < 16; i++)
        for (int k = 0; k < 3; k++) px[i * 4 + k] = (uint8_t)pal[in[4 + i / 4] >> (2 * (i % 4)) & 3][k];
}

static int block_bytes(int format) { return format == IF_BC4 ? 8 : 16; }

static void encode(int format, const uint8_t *px, int w, int h, uint8_t *lin, uint32_t row) {
    for (int y = 0; y < h; y += 4)
        for (int x = 0; x < w; x += 4) {
            uint8_t b[64], *out = lin + (size_t)(y / 4) * row + (size_t)(x / 4) * (size_t)block_bytes(format);
            for (int i = 0; i < 16; i++) {   // past the edge: the edge's texel
                int X = x + i % 4 < w ? x + i % 4 : w - 1, Y = y + i / 4 < h ? y + i / 4 : h - 1;
                memcpy(b + i * 4, px + ((size_t)Y * w + X) * 4, 4);
            }
            switch (format) {
            case IF_BC4: bc4_block(out, b, 4); break;
            case IF_BC5: bc4_block(out, b, 4), bc4_block(out + 8, b + 1, 4); break;
            case IF_BC3: bc3_block(out, b); break;
            default: bc7enc_c_fast_block(out, b); break;
            }
        }
}

// ---- the picture of the controller (the Controls guide): a label on each of its four face buttons, 28 texels square
enum { CAP = 28 };
static const struct { int x, y, action; } k_picture[4] = {{603, 159, B_A}, {561, 200, B_B}, {561, 118, B_X}, {519, 159, B_Y}};

static void picture_face(uint8_t *px, int action, int dev, const InputMap *m, GlyphCanvas *c) {
    memset(c, 0, sizeof *c);
    c->size = CAP;
    GlyphBox b = {CAP / 2.0f, CAP / 2.0f, 34, 34};   // only its symbol shows, the size of the game's letters
    action_icon(c, b, action, dev, m);
    int r = CAP / 2 - 1;
    for (int y = 0; y < CAP; y++) {
        int half = (int)sqrtf((float)(r * r - (y - CAP / 2) * (y - CAP / 2)));
        if (half < 2) continue;
        uint8_t *l = px + ((size_t)y * CAP + CAP / 2 - half) * 4, *e = px + ((size_t)y * CAP + CAP / 2 + half - 1) * 4;
        int from[3], to[3];
        for (int k = 0; k < 3; k++) from[k] = l[k], to[k] = e[k];   // the cap's own shade, from side to side
        for (int x = CAP / 2 - half; x < CAP / 2 + half; x++) {
            float t = (float)(x - CAP / 2 + half) / (float)(2 * half - 1), mark = c->mark[y * CAP + x];
            for (int k = 0; k < 3; k++) {
                float v = (float)from[k] + (float)(to[k] - from[k]) * t;
                px[((size_t)y * CAP + x) * 4 + k] = (uint8_t)lroundf(v + (165 - v) * mark);
            }
        }
    }
}

static void picture(int format, uint8_t *lin, uint32_t row, int dev, const InputMap *m, GlyphCanvas *c) {
    for (int i = 0; i < 4; i++) {
        int x0 = k_picture[i].x - CAP / 2, y0 = k_picture[i].y - CAP / 2;
        uint8_t px[CAP * CAP * 4];
        if (format == IF_RGBA8) {
            for (int y = 0; y < CAP; y++) memcpy(px + y * CAP * 4, lin + (size_t)(y0 + y) * row + (size_t)x0 * 4, CAP * 4);
            picture_face(px, k_picture[i].action, dev, m, c);
            for (int y = 0; y < CAP; y++) memcpy(lin + (size_t)(y0 + y) * row + (size_t)x0 * 4, px + y * CAP * 4, CAP * 4);
        } else if (format == IF_BC3) {   // the blocks it touches, unpacked, and packed again; their alpha stays
            enum { WIDE = CAP + 8 };
            uint8_t all[WIDE * WIDE * 4] = {0}, b[64], alpha[8];
            int bx = x0 & ~3, by = y0 & ~3;
            for (int pass = 0; pass < 2; pass++) {
                for (int y = by; y < y0 + CAP; y += 4)
                    for (int x = bx; x < x0 + CAP; x += 4) {
                        uint8_t *blk = lin + (size_t)(y / 4) * row + (size_t)(x / 4) * 16;
                        if (!pass) bc3_colour(blk, b);
                        for (int k = 0; k < 16; k++) {
                            uint8_t *p = all + ((size_t)(y - by + k / 4) * WIDE + (size_t)(x - bx + k % 4)) * 4;
                            if (pass) memcpy(b + k * 4, p, 3), b[k * 4 + 3] = 255;
                            else memcpy(p, b + k * 4, 3);
                        }
                        if (pass) memcpy(alpha, blk, 8), bc3_block(blk, b), memcpy(blk, alpha, 8);
                    }
                if (pass) break;
                for (int y = 0; y < CAP; y++) memcpy(px + y * CAP * 4, all + ((size_t)(y0 - by + y) * WIDE + (size_t)(x0 - bx)) * 4, CAP * 4);
                picture_face(px, k_picture[i].action, dev, m, c);
                for (int y = 0; y < CAP; y++) memcpy(all + ((size_t)(y0 - by + y) * WIDE + (size_t)(x0 - bx)) * 4, px + y * CAP * 4, CAP * 4);
            }
        }
    }
}

// ---- uploads
static PlatMutex g_lock = PLAT_MUTEX_INIT;   // the canvas and the texels below: uploads run on several threads
static GlyphCanvas g_canvas;
static uint8_t g_px[GLYPH_CELL_MAX * GLYPH_CELL_MAX * 4];
static int g_font;

static void canvas_ready(void) {
    if (!g_font) glyph_font_set(menu_look_font_data()), g_font = 1;
    memset(&g_canvas, 0, sizeof g_canvas);
}

static void redraw(const Icon *ic, int dev, const InputMap *m, uint8_t *lin, uint32_t row) {
    canvas_ready();
    if (ic->kind == I_PICTURE) {
        picture(ic->format, lin, row, dev, m, &g_canvas);
        return;
    }
    g_canvas.size = ic->w > ic->h ? ic->w : ic->h;
    GlyphBox b = {(ic->box[0] + ic->box[2]) / 2.0f, (ic->box[1] + ic->box[3]) / 2.0f, (float)(ic->box[3] - ic->box[1]),
                  (float)(ic->box[2] - ic->box[0])};
    if (ic->kind == I_BARE) b.s = b.w = b.w * 1.4f;   // the box is the sign's alone
    if ((ic->kind == I_STICK_L || ic->kind == I_STICK_R) && b.s > 62) b.s = 62;   // the arrows around it are not a key's size
    draw(&g_canvas, b, ic->kind, ic->arg, dev, m);
    g_canvas.keycap = ic->kind == I_FACE && !g_canvas.has_lit;
    paint(&g_canvas, ic->kind, ic->style, g_px, ic->w, ic->h);
    encode(ic->format, g_px, ic->w, ic->h, lin, row);
}

int glyphs_apply(uint64_t addr, int format, uint32_t w, uint32_t h, uint8_t *lin, uint32_t row) {
    int f = icon_format(format), sized = 0;
    if (f < 0) return 0;
    for (int i = 0; i < NICONS && !sized; i++) sized = k_icons[i].format == f && k_icons[i].w == w && k_icons[i].h == h;
    if (!sized) return 0;
    uint32_t line = f == IF_RGBA8 ? w * 4 : (w + 3) / 4 * (uint32_t)block_bytes(f), lines = f == IF_RGBA8 ? h : (h + 3) / 4;
    if (row < line) return 0;
    uint64_t hash = 0xcbf29ce484222325ull;   // FNV-1a
    for (uint32_t y = 0; y < lines; y++)
        for (uint32_t x = 0; x < line; x++) hash = (hash ^ lin[(size_t)y * row + x]) * 0x100000001b3ull;
    const Icon *ic = NULL;
    for (int i = 0; i < NICONS && !ic; i++)
        if (k_icons[i].hash == hash && k_icons[i].format == f && k_icons[i].w == w && k_icons[i].h == h) ic = &k_icons[i];
    if (!ic) return 0;   // (an upload reads the game's storage: always the original, never our icon)
    int dev = glyphs_kind();
    InputMap m;
    input_map_snapshot(&m);
    if (keeps(ic->kind, ic->arg, dev, &m)) return 1;
    plat_mutex_lock(&g_lock);
    redraw(ic, dev, &m, lin, row);
    plat_mutex_unlock(&g_lock);
    static volatile int32_t first;
    static const char *const names[] = {"Nintendo", "Xbox", "PlayStation", "keyboard"};
    if (!plat_xchg32(&first, 1)) rt_log("glyphs: the game's button icons are drawn for %s (first at %#llx)", names[dev], (unsigned long long)addr);
    return 1;
}

// ---- the texts (the code points: tools/make_shared_fonts.py, docs/research.md "The button icons")
static int text_meaning(uint32_t code, int *kind, int *arg, int *style) {
    static const uint8_t letters[10] = {B_A, B_B, B_X, B_Y, B_L, B_R, B_ZL, B_ZR, 0xff, 0xff};   // SL, SR: Joy-Con only
    static const uint8_t faces[4] = {FACE_A, FACE_B, FACE_X, FACE_Y};   // by place: right, bottom, top, left
    enum { ALL = GLYPH_UP | GLYPH_DOWN | GLYPH_LEFT | GLYPH_RIGHT };
    *kind = I_BUTTON, *style = code >= 0xE0E0 ? IS_FILL : IS_RING;
    uint32_t k = code >= 0xE0E0 && code <= 0xE0E9 ? code - 0xE0E0 : code - 0xE0A0;
    if (k < 10) return *arg = letters[k], letters[k] != 0xff;
    if (code >= 0xE0AB && code <= 0xE0AE) return *kind = I_FACE, *arg = faces[code - 0xE0AB], 1;
    switch (code) {
    case 0xE0B3: case 0xE0B5: case 0xE0EF: case 0xE0F1: *arg = B_PLUS; return 1;
    case 0xE0B4: case 0xE0B6: case 0xE0F0: case 0xE0F2: *arg = B_MINUS; return 1;
    case 0xE0C1: case 0xE101: *kind = I_STICK_L, *arg = ALL; return 1;
    case 0xE0C2: case 0xE102: *kind = I_STICK_R, *arg = ALL; return 1;
    default: return 0;
    }
}

int glyphs_text_differs(uint32_t code) {
    int kind, arg, style;
    if (!text_meaning(code, &kind, &arg, &style)) return 0;
    InputMap m;
    input_map_snapshot(&m);
    return !keeps(kind, arg, glyphs_kind(), &m);
}

static void text_draw(int kind, int arg, int style, int dev, const InputMap *m, uint8_t *px, int w, int h, int row, int top) {
    canvas_ready();
    // drawn as large as the canvas takes and averaged down: a text's icons are 20 to 60 texels high
    int k = GLYPH_CELL_MAX / (w > h ? w : h);
    if (k > 4) k = 4;
    g_canvas.size = (w > h ? w : h) * k;
    GlyphBox b = {w * k / 2.0f, h * k / 2.0f, (float)(h * k), (float)(w * k)};
    draw(&g_canvas, b, kind, arg, dev, m);
    g_canvas.keycap = kind == I_FACE && !g_canvas.has_lit;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            float v = 0;
            for (int j = 0; j < k * k; j++) v += coverage(&g_canvas, kind, style, x * k + j % k, y * k + j / k);
            v = v * (float)top / (float)(k * k);
            px[(size_t)y * (size_t)row + (size_t)x] = (uint8_t)lroundf(v > (float)top ? (float)top : v);
        }
}

int glyphs_text_draw(uint32_t code, uint8_t *px, int w, int h, int row, int top) {
    int kind, arg, style, dev = glyphs_kind();
    if (w < 4 || h < 4 || w > GLYPH_CELL_MAX || h > GLYPH_CELL_MAX || !text_meaning(code, &kind, &arg, &style)) return 0;
    InputMap m;
    input_map_snapshot(&m);
    if (keeps(kind, arg, dev, &m)) return 0;
    plat_mutex_lock(&g_lock);
    text_draw(kind, arg, style, dev, &m, px, w, h, row, top);
    plat_mutex_unlock(&g_lock);
    return 1;
}

// ---- --probe-glyphs
static void probe_save(const char *dir, const char *name, const uint8_t *rgb, int w, int h) {
    char path[1024];
    snprintf(path, sizeof path, "%s/glyphs-%s.ppm", dir, name);
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    fwrite(rgb, 3, (size_t)w * h, f);
    fclose(f);
    printf("probe-glyphs: %s\n", path);
}

int probe_glyphs(const char *dir) {
    static const char *const names[] = {"nintendo", "xbox", "playstation", "keyboard"};
    enum { COLS = 12, STEP = 136, ROWS = (NICONS + COLS - 1) / COLS, W = COLS * STEP, H = (ROWS + 1) * STEP };
    int bad = 0;
#define CHECK(ok, what) (printf("  %s: %s\n", (ok) ? "ok" : "FAIL", what), bad += !(ok))
    input_map_reset();
    InputMap m = input_map;   // the defaults: no gamepad here, so pad_of takes the setting's layout
    CHECK(pad_of(&m, B_A) == PAD_EAST, "the game's A is the right button by default");
    for (int kind = I_BUTTON; kind <= I_PICTURE; kind++) {
        if (kind == I_BARE) continue;
        CHECK(keeps(kind, kind == I_BUTTON ? B_A : kind == I_FACE ? FACE_A : 0, GLYPHS_NINTENDO, &m), "Switch labels keep the game's icon");
    }
    CHECK(keeps(I_FACE, FACE_A, GLYPHS_XBOX, &m), "the diamond with the right button filled is right on any controller");
    CHECK(!keeps(I_BUTTON, B_A, GLYPHS_XBOX, &m) && !keeps(I_FACE, FACE_A, GLYPHS_KEYBOARD, &m), "a letter and a key are drawn");
    uint8_t b4[8], in[16];
    int worst = 0;
    for (int i = 0; i < 16; i++) in[i] = (uint8_t)(i * 17);
    bc4_block(b4, in, 1);
    for (int i = 0; i < 16; i++) {
        uint64_t bits = 0;
        for (int k = 0; k < 6; k++) bits |= (uint64_t)b4[2 + k] << (8 * k);
        int s = (int)(bits >> (3 * i) & 7), v = s == 0 ? b4[0] : s == 1 ? b4[1] : ((8 - s) * b4[0] + (s - 1) * b4[1]) / 7;
        if (abs(v - in[i]) > worst) worst = abs(v - in[i]);
    }
    CHECK(worst <= 19, "a BC4 block reads back within half a step");
    uint8_t *rgb = malloc((size_t)W * H * 3), *lin = malloc(GLYPH_CELL_MAX * GLYPH_CELL_MAX * 4);
    if (!rgb || !lin) return 1;
    for (int dev = 0; dev < 4; dev++) {
        for (size_t i = 0; i < (size_t)W * H; i++) rgb[i * 3] = 70, rgb[i * 3 + 1] = 130, rgb[i * 3 + 2] = 90;
        int drawn = 0;
        for (int i = 0; i < NICONS; i++) {
            const Icon *ic = &k_icons[i];
            if (ic->kind == I_PICTURE || keeps(ic->kind, ic->arg, dev, &m)) continue;
            redraw(ic, dev, &m, lin, (ic->w + 3) / 4 * (uint32_t)block_bytes(ic->format));
            drawn++;
            for (int y = 0; y < ic->h; y++)
                for (int x = 0; x < ic->w; x++) {
                    const uint8_t *p = g_px + ((size_t)y * ic->w + x) * 4;
                    uint8_t *q = rgb + ((size_t)(i / COLS * STEP + y) * W + (size_t)(i % COLS * STEP + x)) * 3;
                    int cover = ic->style == IS_FILL || ic->style == IS_RING, a = cover ? p[0] : p[3];
                    for (int k = 0; k < 3; k++) q[k] = (uint8_t)((q[k] * (255 - a) + (cover ? 255 : p[k]) * a) / 255);
                }
        }
        int x0 = 0;
        for (uint32_t code = 0xE0A0; code <= 0xE102; code++) {   // the texts' row
            int kind, arg, style;
            if (!text_meaning(code, &kind, &arg, &style) || keeps(kind, arg, dev, &m) || x0 + 48 > W) continue;
            uint8_t t[48 * 42];
            text_draw(kind, arg, style, dev, &m, t, 48, 42, 48, 255);
            for (int y = 0; y < 42; y++)
                for (int x = 0; x < 48; x++)
                    for (int k = 0; k < 3; k++) {
                        uint8_t *q = rgb + ((size_t)(ROWS * STEP + y) * W + (size_t)(x0 + x)) * 3 + k;
                        *q = (uint8_t)((*q * (255 - t[y * 48 + x]) + 255 * t[y * 48 + x]) / 255);
                    }
            x0 += 54;
        }
        CHECK(dev == GLYPHS_NINTENDO ? drawn == 0 : drawn > 20, names[dev]);
        if (dir && drawn) probe_save(dir, names[dev], rgb, W, H);
    }
    free(rgb), free(lin);
#undef CHECK
    printf("probe-glyphs: %s\n", bad ? "FAIL" : "ok");
    return bad != 0;
}
