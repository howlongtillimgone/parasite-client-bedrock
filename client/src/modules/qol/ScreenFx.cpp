// Screen effects (QoL, purely visual): motion blur, hue and saturation, deep fry, upside down. DirectX 11 only.
#include "pch.hpp"
#include "modules/Registry.hpp"
#include "render/PostFx.hpp"

namespace pc::features {
namespace {

class ScreenFxModule : public Module {
public:
    using Module::Module;
    bool available() const override { return postfx::supported(); }
    std::string unavailableReason() const override { return postfx::status(); }
};

class MotionBlur final : public ScreenFxModule {
public:
    MotionBlur() : ScreenFxModule("view.motionblur", "Motion Blur", "Blends each frame with the last ones for a smooth, blurred look when you turn.", Category::View, gate::Scope::QoL) {
        m_amount = &addFloat("amount", "Strength", 0.5f, 0.1f, 0.9f, "%.2f");
    }
    void onFrame() override { auto& p = postfx::frameParams(); p.motionBlur = std::max(p.motionBlur, *m_amount); }
private:
    float* m_amount;
};

class HueChanger final : public ScreenFxModule {
public:
    HueChanger() : ScreenFxModule("view.hue", "Hue Changer", "Shifts the colours of the whole game, or cycles through them.", Category::View, gate::Scope::QoL) {
        m_hue = &addFloat("hue", "Hue shift", 0, -180, 180, "%.0f°");
        m_sat = &addFloat("saturation", "Saturation", 1.2f, 0.f, 2.5f, "%.2f");
        m_cycle = &addBool("cycle", "Cycle through colours", false);
        m_speed = &addFloat("speed", "Cycle speed", 30, 5, 180, "%.0f°/s");
    }
    void onFrame() override {
        auto& p = postfx::frameParams();
        float h = *m_hue;
        if (*m_cycle) h = std::fmod((float)(GetTickCount64() % 3600000) / 1000.f * *m_speed, 360.f) - 180.f;
        p.hue += h;
        p.saturation *= *m_sat;
    }
private:
    float *m_hue, *m_sat, *m_speed; bool* m_cycle;
};

class DeepFry final : public ScreenFxModule {
public:
    DeepFry() : ScreenFxModule("view.deepfry", "Deep Fry", "Over-sharpened, over-saturated, crunchy. For screenshots and laughs.", Category::View, gate::Scope::QoL) {
        m_amount = &addFloat("amount", "Crunch", 0.6f, 0.1f, 1.f, "%.2f");
    }
    void onFrame() override { auto& p = postfx::frameParams(); p.fry = std::max(p.fry, *m_amount); }
private:
    float* m_amount;
};

class UpsideDown final : public ScreenFxModule {
public:
    UpsideDown() : ScreenFxModule("view.upsidedown", "Upside Down", "Turns the game picture upside down (or mirrors it). Your controls stay the same.", Category::View, gate::Scope::QoL) {
        m_mode = &addChoice("mode", "Flip", { "Upside down", "Mirrored", "Both" }, 0);
    }
    void onFrame() override {
        auto& p = postfx::frameParams();
        p.flipY = p.flipY || *m_mode == 0 || *m_mode == 2;
        p.flipX = p.flipX || *m_mode == 1 || *m_mode == 2;
    }
private:
    int* m_mode;
};

} // namespace

void addScreenFx(std::vector<std::unique_ptr<Module>>& v) {
    v.push_back(std::make_unique<MotionBlur>());
    v.push_back(std::make_unique<HueChanger>());
    v.push_back(std::make_unique<DeepFry>());
    v.push_back(std::make_unique<UpsideDown>());
}

} // namespace pc::features
