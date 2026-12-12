// Fullbright (your own worlds): real Night Vision through the in-game server. (Zoom moved to CameraFeatures.cpp.)
#include "pch.hpp"
#include "modules/Registry.hpp"
#include "gate/ModeGate.hpp"
#include "input/Input.hpp"
#include "sdk/Options.hpp"
#include "sdk/Effects.hpp"
#include "sdk/GameData.hpp"

namespace pc::features {
namespace {

// Real Night Vision on your player, added through the in-game server like a potion (so it looks exactly like
// night vision). A 30-second effect is kept topped up while it's on, and removed when it's switched off.
class Fullbright final : public Module {
public:
    Fullbright() : Module("vision.fullbright", "Fullbright", "Night Vision on your player, exactly like the potion effect (no particles), for as long as it's on.",
                          Category::Vision, gate::Scope::OpSelf) {}
    bool available() const override { return sdk::playerDataValid() && sdk::effects::ready(); }
    std::string unavailableReason() const override {
        return !sdk::playerDataValid() ? "waiting for your player's game data (join a world)" : "night vision unavailable (" + sdk::effects::status() + ")";
    }
    void onHostServerTick(sdk::PlayerTick& t) override {
        if (!gate::allows(scope())) return;
        const int left = sdk::effects::remaining(t.actor(), sdk::effects::kNightVision);
        if (left < 400 && sdk::effects::add(t.actor(), sdk::effects::kNightVision, 600, 0, false)) m_added = t.actor();
    }
    void onPlayerTickInactive(sdk::PlayerTick& t) override {
        // Remove it on the server thread; from elsewhere (leaving / unloading) it simply runs out within 30 s.
        if (!t.server() || t.offThread() || !m_added || m_added != t.actor()) return;
        sdk::effects::remove(t.actor(), sdk::effects::kNightVision);
        m_added = 0;
    }
private:
    uintptr_t m_added = 0;
};

} // namespace

std::unique_ptr<Module> makeFullbright() { return std::make_unique<Fullbright>(); }

} // namespace pc::features
