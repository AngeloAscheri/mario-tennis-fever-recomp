// The start screen's logo and motion (launcher_logo.h), split from launcher.cpp, which keeps the pages.
#include <math.h>

#include "ui/launcher/launcher_logo.h"

// mtf-recomp: the same shapes as tools/build/icon.py draws: a tennis ball with its two seams on a court-green rounded
// square, in place of mkw-recomp's chequered flag.
void launcher_logo(ImDrawList *dl, ImVec2 p, float size) {
    auto at = [&](float x, float y) { return ImVec2(p.x + x * size, p.y + y * size); };
    ImU32 top = IM_COL32(46, 150, 84, 255), bottom = IM_COL32(20, 86, 48, 255);
    // the rounded square with its gradient: the gradient filled square, its corners cut by the background's colour
    // would show on a picture; so a rounded fill, then the gradient clipped inside its straight middle band
    float r = 0.18f;
    dl->AddRectFilled(at(0, 0), at(1, 1), top, r * size);
    dl->AddRectFilled(at(0, 0.5f), at(1, 1), bottom, r * size, ImDrawFlags_RoundCornersBottom);
    dl->AddRectFilledMultiColor(at(0, r), at(1, 1 - r), top, top, bottom, bottom);
    // the ball (icon.py BALL_C, BALL_R): its felt, darker away from the light at the top left
    const float cx = 0.5f, cy = 0.5f, br = 0.33f;
    dl->AddCircleFilled(at(cx, cy), br * size, IM_COL32(150, 176, 20, 255), 64);
    dl->AddCircleFilled(at(cx - 0.035f, cy - 0.035f), (br - 0.035f) * size, IM_COL32(214, 232, 52, 255), 64);
    // the seams (SEAM_DX, SEAM_R, SEAM_W): arcs of circles centred beside the ball, the part inside it
    const float sdx = 0.45f, sr = 0.30f, sw = 0.028f;
    for (int side = -1; side <= 1; side += 2) {
        float ox = cx + side * sdx;
        // where the seam circle meets the ball: the arc between those angles lies inside it
        float d = sdx, a = acosf((d * d + sr * sr - br * br) / (2 * d * sr));
        float mid = side < 0 ? 0.0f : 3.14159265f;
        dl->PathArcTo(at(ox, cy), sr * size, mid - a, mid + a, 32);
        dl->PathStroke(IM_COL32(250, 250, 245, 255), 0, sw * size);
    }
}

float launcher_ease_out(float p) {
    p = fminf(1.0f, fmaxf(0.0f, p));
    return 1 - (1 - p) * (1 - p) * (1 - p);
}

// As Dusklight's start screen does: the elements come in one after the other.
float launcher_intro(double t0, int i) {
    if (t0 <= 0) return 1;
    return launcher_ease_out((float)((ImGui::GetTime() - t0 - 0.08 * i) / 0.35));
}

// One call fades whatever an element drew, its shapes and its text alike. The hit box stays put.
void launcher_intro_apply(ImDrawList *dl, int start, float k, float scale) {
    if (k >= 1) return;
    float dy = (1 - k) * 12 * scale;
    for (int i = start; i < dl->VtxBuffer.Size; i++) {
        ImDrawVert &v = dl->VtxBuffer[i];
        v.pos.y += dy;
        ImU32 a = (v.col >> IM_COL32_A_SHIFT) & 0xFF;
        v.col = (v.col & ~IM_COL32_A_MASK) | ((ImU32)(a * k) << IM_COL32_A_SHIFT);
    }
}

bool launcher_fade(ImDrawList *dl, float w, float h, ImU32 c, double t0, float secs) {
    float k = launcher_ease_out((float)((ImGui::GetTime() - t0) / secs));
    if (k >= 1) return false;
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(w, h), (c & ~IM_COL32_A_MASK) | ((ImU32)(255 * (1 - k)) << IM_COL32_A_SHIFT));
    return true;
}
