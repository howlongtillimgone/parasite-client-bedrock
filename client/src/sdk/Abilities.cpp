#include "pch.hpp"
#include "sdk/Abilities.hpp"
#include "core/Log.hpp"

namespace pc::sdk::abilities {
namespace {
    Layout g_layout;
    std::mutex g_mutex;

    float f32(const uint8_t* p) { float f; memcpy(&f, p, 4); return f; }
    bool approx(float a, float b) { return std::fabs(a - b) < 1e-4f; }
}

// Recognises the base table by its shape: abilities 0..12 are on/off entries sharing one type byte with 0/1
// values, abilities 13 and 14 (fly and walk speed) are numbers with another type byte and sane values.
// This doesn't depend on the current speeds, so changed values (from an earlier session) don't break it.
static bool shapeAt(const uint8_t* c, size_t n, long base, int stride, int valueOff, uint8_t& bt, uint8_t& ft) {
    // Strict on entry types (a fully loaded base layer has every entry set: Bool = 2, Float = 3; "unset" = 1
    // means the player is still loading, so nothing is accepted then). Values are only checked for the speeds,
    // so a damaged on/off value can still be found and repaired.
    if (base < 0 || (size_t)(base + 19 * stride) > n) return false;
    bt = 2; ft = 3;
    for (int i = 0; i <= 18; ++i) {
        const bool isFloat = i == kFlySpeed || i == kWalkSpeed;
        const uint8_t t = c[base + i * stride];
        if (i >= 15) { if (t != bt && t != 1) return false; continue; }   // 15..18: set or unset
        if (t != (isFloat ? ft : bt)) return false;
        if (isFloat) {
            const float f = f32(c + base + i * stride + valueOff);
            if (!std::isfinite(f) || f <= 0.f || f > 10.f) return false;
        }
    }
    return true;
}

Layout calibrate(const uint8_t* c, size_t n) {
    Layout L;
    // Prefer the layout seen before (1.26.70.3: base 0x108, 12-byte entries, value at +4).
    const int strides[] = { 12, 8, 16 };
    const int offs[] = { 4, 8 };
    for (int stride : strides) {
        for (int valueOff : offs) {
            for (long base = 0; (size_t)(base + 15 * stride) <= n; base += 4) {
                uint8_t bt, ft;
                if (!shapeAt(c, n, base, stride, valueOff, bt, ft)) continue;
                L.ok = true; L.base = (int)base; L.stride = stride; L.valueOff = valueOff; L.boolType = bt; L.floatType = ft;
                L.why = std::format("base +0x{:X}, {} bytes per ability, value at +{}, bool type {}, float type {}", base, stride, valueOff, bt, ft);
                std::lock_guard lock(g_mutex);
                if (!g_layout.ok) log::info("Abilities: layout found ({})", L.why);
                g_layout = L;
                return L;
            }
        }
    }
    L.why = "ability table not recognised";
    return L;
}

bool stillValid(const uint8_t* c, size_t n) {
    const Layout& L = g_layout;
    uint8_t bt, ft;
    return L.ok && shapeAt(c, n, L.base, L.stride, L.valueOff, bt, ft) && bt == L.boolType && ft == L.floatType;
}

const Layout& layout() { return g_layout; }

int repairOwnDamage(uint8_t* c, size_t n) {
    const Layout& L = g_layout;
    if (!L.ok || !stillValid(c, n)) return 0;
    int fixed = 0;
    // On/off entries must hold 0 or 1. An earlier build could write a speed value into Build/Mine (both were on).
    for (int i = 0; i <= 12; ++i) {
        uint32_t v;
        memcpy(&v, c + L.base + i * L.stride + L.valueOff, 4);
        if (v > 1) { const uint32_t one = (v & 0xFF) ? 1u : 0u; memcpy(c + L.base + i * L.stride + L.valueOff, &one, 4); ++fixed; }
    }
    // The same build could set two unset entries of the layer before this one to 1; unset entries hold 0.
    for (int back : { 4, 3 }) {
        const int off = L.base - back * L.stride;
        if (off < 0) continue;
        if (c[off] == 1 && c[off + L.valueOff] == 1) { c[off + L.valueOff] = 0; ++fixed; }
    }
    return fixed;
}

bool getBool(uint8_t* c, int i, bool& out) {
    const Layout& L = g_layout;
    if (!L.ok) return false;
    out = c[L.base + i * L.stride + L.valueOff] != 0;
    return true;
}

bool setBool(uint8_t* c, int i, bool v) {
    const Layout& L = g_layout;
    if (!L.ok) return false;
    c[L.base + i * L.stride] = L.boolType;
    c[L.base + i * L.stride + L.valueOff] = v ? 1 : 0;
    return true;
}

bool getFloat(uint8_t* c, int i, float& out) {
    const Layout& L = g_layout;
    if (!L.ok) return false;
    memcpy(&out, c + L.base + i * L.stride + L.valueOff, 4);
    return true;
}

bool setFloat(uint8_t* c, int i, float v) {
    const Layout& L = g_layout;
    if (!L.ok) return false;
    c[L.base + i * L.stride] = L.floatType;
    memcpy(c + L.base + i * L.stride + L.valueOff, &v, 4);
    return true;
}

} // namespace pc::sdk::abilities
