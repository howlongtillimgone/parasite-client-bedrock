#include "pch.hpp"
#include "render/Draw3D.hpp"
#include "sdk/World.hpp"
#include "ui/Theme.hpp"

namespace pc::draw3d {

bool ready() { return sdk::world::cameraReady(); }

void line(ImDrawList* dl, const sdk::Vec3& a, const sdk::Vec3& b, ImU32 col, float thickness) {
    const float dx = b.x - a.x, dy = b.y - a.y, dz = b.z - a.z;
    const float len = std::sqrt(dx * dx + dy * dy + dz * dz);
    const int pieces = std::clamp((int)std::ceil(len / 1.0f), 1, 96);
    ImVec2 prev;
    bool prevOk = sdk::world::project(a, prev);
    for (int i = 1; i <= pieces; ++i) {
        const float t = (float)i / pieces;
        const sdk::Vec3 p{ a.x + dx * t, a.y + dy * t, a.z + dz * t };
        ImVec2 cur;
        const bool ok = sdk::world::project(p, cur);
        if (ok && prevOk) dl->AddLine(prev, cur, col, thickness);
        prev = cur;
        prevOk = ok;
    }
}

void box(ImDrawList* dl, const sdk::Vec3& mn, const sdk::Vec3& mx, ImU32 col, float thickness) {
    const sdk::Vec3 c[8] = {
        { mn.x, mn.y, mn.z }, { mx.x, mn.y, mn.z }, { mx.x, mn.y, mx.z }, { mn.x, mn.y, mx.z },
        { mn.x, mx.y, mn.z }, { mx.x, mx.y, mn.z }, { mx.x, mx.y, mx.z }, { mn.x, mx.y, mx.z },
    };
    static constexpr int e[12][2] = { {0,1},{1,2},{2,3},{3,0},{4,5},{5,6},{6,7},{7,4},{0,4},{1,5},{2,6},{3,7} };
    for (const auto& k : e) line(dl, c[k[0]], c[k[1]], col, thickness);
}

bool label(ImDrawList* dl, const sdk::Vec3& at, const char* text, ImU32 col, float size) {
    ImVec2 p;
    if (!sdk::world::project(at, p)) return false;
    ImFont* f = ImGui::GetFont();
    if (size <= 0) size = ImGui::GetFontSize();
    const ImVec2 ts = f->CalcTextSizeA(size, FLT_MAX, 0.f, text);
    const ImVec2 a(p.x - ts.x * 0.5f - 5, p.y - ts.y - 4), b(p.x + ts.x * 0.5f + 5, p.y);
    dl->AddRectFilled(a, b, ImGui::GetColorU32(ui::ink(0.72f)), 4.f);
    dl->AddText(f, size, ImVec2(a.x + 5, a.y + 2), col, text);
    return true;
}

} // namespace pc::draw3d
