#pragma once
// What the game is told about your mouse and keyboard, kept free of game and Windows code so tests\GateTests can check it.
#include <bitset>
#include <cmath>
#include <cstdint>
#include <deque>
#include <vector>

namespace pc::input::logic {

// ---- Mouse: one of these per connected mouse, because each one counts its own position.
// Position = base + scale * (raw - rawBase), re-based whenever the scale changes, so a change never makes a jump.
struct Axis {
    bool init = false;
    int64_t lastRaw = 0, lastOut = 0, rawBase = 0, outBase = 0;
    double scale = 1.0;
    int64_t apply(int64_t raw, double want) {
        if (!init) { init = true; lastRaw = rawBase = raw; lastOut = outBase = raw; scale = want; }
        if (want != scale) { rawBase = lastRaw; outBase = lastOut; scale = want; }
        lastRaw = raw;
        lastOut = outBase + (int64_t)std::llround((double)(raw - rawBase) * scale);
        return lastOut;
    }
};

struct MouseSample {
    uint32_t buttons = 0;
    int64_t x = 0, y = 0;             // movement so far
    int64_t screenX = 0, screenY = 0; // where the pointer is (not in the oldest GameInput)
    int64_t wheelX = 0, wheelY = 0;
};
struct MouseTweaks { bool block = false; double scale = 1.0; bool wheel = true; int cps[2] = { 0, 0 }; };
using ClickLog = std::deque<uint64_t>;

class MouseFeed {
public:
    // Changes `s` to what the game should see. (dx, dy) is the real movement since the last sample, even while blocked.
    void apply(MouseSample& s, const MouseTweaks& t, uint64_t now, ClickLog (&clicks)[2], float& dx, float& dy) {
        dx = m_init ? (float)(s.x - m_lastX) : 0.f;
        dy = m_init ? (float)(s.y - m_lastY) : 0.f;
        m_init = true; m_lastX = s.x; m_lastY = s.y;

        // A scale of 0 holds an axis still, and it carries on from the same place afterwards.
        const double move = t.block ? 0.0 : t.scale, roll = t.block || !t.wheel ? 0.0 : 1.0;
        s.x = m_x.apply(s.x, move);
        s.y = m_y.apply(s.y, move);
        s.wheelX = m_wx.apply(s.wheelX, roll);
        s.wheelY = m_wy.apply(s.wheelY, roll);
        if (!t.block) { m_screenX = s.screenX; m_screenY = s.screenY; }
        s.screenX = m_screenX; s.screenY = m_screenY;
        if (t.block) s.buttons = 0;

        // Click limiter: a press beyond the limit is held back until the button is released.
        for (int b = 0; b < 2; ++b) {
            const uint32_t bit = 1u << b;
            const bool down = (s.buttons & bit) != 0;
            auto& q = clicks[b];
            while (!q.empty() && now - q.front() > 1000) q.pop_front();
            if (down && !m_down[b]) {
                m_drop[b] = t.cps[b] > 0 && (int)q.size() >= t.cps[b];
                if (!m_drop[b]) q.push_back(now);
            }
            if (!down) m_drop[b] = false;
            m_down[b] = down;
            if (m_drop[b]) s.buttons &= ~bit;
        }
    }
private:
    Axis m_x, m_y, m_wx, m_wy;
    bool m_init = false, m_down[2]{}, m_drop[2]{};
    int64_t m_lastX = 0, m_lastY = 0, m_screenX = 0, m_screenY = 0;
};

// ---- Keyboard: the game follows key-down and key-up window messages. This works out which extra ones to give it so that
// held keys look pressed and hidden keys look released, and which real ones to keep back. Window thread only.
class KeyFeed {
public:
    using Keys = std::bitset<256>;
    struct Event { uint8_t vk; bool down; };

    // physical(vk): is that key really down, with the game in front? Held keys are pressed again on every call.
    template <class Physical> std::vector<Event> wish(const Keys& held, const Keys& hidden, Physical&& physical) {
        std::vector<Event> out;
        const Keys touched = m_held | m_hidden | held | hidden;
        for (int vk = 1; vk < 256; ++vk) {
            if (!touched[vk]) continue;
            if (hidden[vk] && !m_hidden[vk]) m_before[vk] = m_seen[vk];
            // Afterwards a key only stays down if you're still holding it and the game knew about it before.
            const bool now = hidden[vk] ? false : held[vk] ? true : (m_hidden[vk] ? m_before[vk] : m_seen[vk]) && physical(vk);
            if (now != m_seen[vk] || (now && held[vk])) out.push_back({ (uint8_t)vk, now });
            m_seen[vk] = now;
        }
        m_held = held;
        m_hidden = hidden;
        return out;
    }
    // A real key message. Returns false when the game shouldn't get it.
    bool pass(uint8_t vk, bool down) {
        if (!down) m_before[vk] = false;
        if (down ? m_hidden[vk] : m_held[vk]) return false;
        m_seen[vk] = down;
        return true;
    }
private:
    Keys m_seen, m_before, m_held, m_hidden;
};

} // namespace pc::input::logic
