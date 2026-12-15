// The start screen's background (launcher_backdrop.h): a flat dark window, with the player's splash.png as the main
// page's picture when there is one. Split from launcher.cpp, which keeps the pages.
#include <SDL3/SDL.h>
#include <math.h>

#include <initializer_list>
#include <stdio.h>
#include <stdlib.h>

#include "imgui.h"
#include "ui/launcher/launcher_backdrop.h"
#include "ui/launcher/launcher_look.h"

extern "C" {
#include "platform/platform.h"
}

static SDL_Texture *g_splash;   // splash.png next to the executable, the player's own picture
static int g_splash_w, g_splash_h;

void backdrop_load(SDL_Renderer *ren, const char *exe_dir) {
    char path[1100];
    snprintf(path, sizeof path, "%s/splash.png", exe_dir);
    if (!plat_file_exists(path)) return;
    SDL_Surface *s = SDL_LoadPNG(path);
    if (!s) return;
    g_splash = SDL_CreateTextureFromSurface(ren, s);
    g_splash_w = s->w, g_splash_h = s->h;
    SDL_DestroySurface(s);
}

void backdrop_free(void) {
    if (g_splash) SDL_DestroyTexture(g_splash);
    g_splash = nullptr;
}

bool backdrop_has_picture(void) { return g_splash != nullptr; }

// mtf-recomp: a tennis court seen from behind its near baseline, in the dark tones of the page, as the main page's
// picture, in place of mkw-recomp's waving chequered flag: the lines of a real court (metres) in perspective, large,
// past the window's right and lower edges, and the net. Only drawn lines: no art of the game.
static void court(ImDrawList *dl, float w, float h) {
    const float half_d = 5.485f, half_s = 4.115f, len = 23.77f, mid = len / 2, service = 6.40f;
    const float cam_h = 3.0f, dist = 4.0f;   // the eye 3 m up, 4 m behind the near baseline
    const float k = h * 1.16f, side = h * 0.55f, hz = h * 0.18f, cx = w * 0.70f;
    auto at = [&](float x, float z, float y = 0) {   // x across, z away from the near baseline, y up
        float d = z + dist;
        return ImVec2(cx + x * side / d, hz + (cam_h - y) * k / d);
    };
    const ImU32 surface = IM_COL32(22, 27, 37, 255), outside = IM_COL32(19, 23, 31, 255);
    const ImU32 line = IM_COL32(52, 60, 76, 255), net = IM_COL32(40, 46, 58, 255);
    // the ground around the court, then the court
    dl->AddQuadFilled(at(-half_d - 3.5f, -dist + 0.5f), at(half_d + 3.5f, -dist + 0.5f), at(half_d + 3.5f, len + 5),
                      at(-half_d - 3.5f, len + 5), outside);
    dl->AddQuadFilled(at(-half_d, 0), at(half_d, 0), at(half_d, len), at(-half_d, len), surface);
    // a line from (x0, z0) to (x1, z1), as wide as 5 cm at its depth: a quad, so it narrows with the distance
    auto paint = [&](float x0, float z0, float x1, float z1) {
        const float hw = 0.05f;
        bool along = fabsf(x1 - x0) < fabsf(z1 - z0);
        float ox = along ? hw : 0, oz = along ? 0 : hw;
        dl->AddQuadFilled(at(x0 - ox, z0 - oz), at(x1 - ox, z1 - oz), at(x1 + ox, z1 + oz), at(x0 + ox, z0 + oz), line);
    };
    for (float z : {0.0f, len}) paint(-half_d, z, half_d, z);                       // baselines
    for (float x : {-half_d, half_d, -half_s, half_s}) paint(x, 0, x, len);       // doubles and singles sidelines
    for (float z : {mid - service, mid + service}) paint(-half_s, z, half_s, z);   // service lines
    paint(0, mid - service, 0, mid + service);                                     // centre service line
    for (float z : {0.0f, len - 0.2f}) paint(0, z, 0, z + 0.2f);                  // centre marks
    // the net: posts 0.914 m outside the doubles lines, its band, a mesh of vertical cords
    const float post = half_d + 0.914f, top_post = 1.07f, top_mid = 0.914f;
    for (float x : {-post, post}) dl->AddLine(at(x, mid), at(x, mid, top_post), line, fmaxf(1.0f, h * 0.004f));
    for (int i = 0; i <= 40; i++) {
        float x = -post + 2 * post * i / 40, y = top_mid + (top_post - top_mid) * fabsf(x) / post;
        dl->AddLine(at(x, mid, 0.05f), at(x, mid, y), net, 1.0f);
    }
    for (int i = 0; i < 40; i++) {   // the white band along its top, sagging to the middle
        float x0 = -post + 2 * post * i / 40, x1 = -post + 2 * post * (i + 1) / 40;
        float y0 = top_mid + (top_post - top_mid) * fabsf(x0) / post, y1 = top_mid + (top_post - top_mid) * fabsf(x1) / post;
        dl->AddQuadFilled(at(x0, mid, y0), at(x1, mid, y1), at(x1, mid, y1 - 0.06f), at(x0, mid, y0 - 0.06f), line);
    }
    // the left of the window back to the page's colour, under the menu, through a long fade
    ImU32 bg = LOOK_BG, none = IM_COL32(18, 21, 27, 0);
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(w * 0.34f, h), bg);
    dl->AddRectFilledMultiColor(ImVec2(w * 0.34f - 1, 0), ImVec2(w * 0.66f, h), bg, none, none, bg);
    // and the bottom, under the state and the version: their text on the page's colour, not on a line
    dl->AddRectFilledMultiColor(ImVec2(0, h * 0.70f), ImVec2(w, h * 0.86f), none, none, bg, bg);
    dl->AddRectFilled(ImVec2(0, h * 0.86f - 1), ImVec2(w, h), bg);
}

// ---- the background: the window's flat colour (no art of the game ships with the port). picture (the main page): the
// player's splash.png over the whole window, darkened on the left under the menu; without one, the court.
void backdrop_draw(ImDrawList *dl, float w, float h, bool picture) {
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(w, h), LOOK_BG);
    if (!picture) return;
    if (!g_splash) {
        court(dl, w, h);
        return;
    }
    float k = fmaxf(w / g_splash_w, h / g_splash_h), sw = g_splash_w * k, sh = g_splash_h * k;
    dl->AddImage((ImTextureID)(intptr_t)g_splash, ImVec2((w - sw) / 2, (h - sh) / 2), ImVec2((w + sw) / 2, (h + sh) / 2));
    ImU32 dark = IM_COL32(18, 21, 27, 235), none = IM_COL32(18, 21, 27, 0);
    dl->AddRectFilledMultiColor(ImVec2(0, 0), ImVec2(w * 0.62f, h), dark, none, none, dark);
    dl->AddRectFilledMultiColor(ImVec2(0, h * 0.75f), ImVec2(w, h), none, none, dark, dark);
}
