// Mining and combat features for your own worlds that work through the game's GameMode:
// Instant Break (self) and Reach (solo). The GameMode hooks only act on your own player's GameMode
// (client and in-game server) and check the gate again on every call.
#include "pch.hpp"
#include "modules/Registry.hpp"
#include "gate/ModeGate.hpp"
#include "sdk/GameData.hpp"
#include "sdk/World.hpp"

namespace pc::features {
namespace {

class InstantBreak final : public Module {
public:
    InstantBreak() : Module("world.instabreak", "Instant Break", "Blocks break the moment you start mining them.", Category::World, gate::Scope::OpSelf) {}
    bool available() const override { return sdk::playerDataValid(); }
    std::string unavailableReason() const override { return "waiting for your player's game data (join a world)"; }
    void onFrame() override { sdk::world::setInstantBreak(true); }
    void onDisable() override { sdk::world::setInstantBreak(false); }
};

class Reach final : public Module {
public:
    Reach() : Module("combat.reach", "Reach", "Hit and use things further away. Only while you're alone in your world.", Category::Combat, gate::Scope::OpSolo) {
        m_blocks = &addFloat("blocks", "Distance", 8.f, 6.f, 12.f, "%.1f blocks");
    }
    bool available() const override { return sdk::playerDataValid(); }
    std::string unavailableReason() const override { return "waiting for your player's game data (join a world)"; }
    void onFrame() override { sdk::world::setReach(*m_blocks); }
    void onDisable() override { sdk::world::setReach(0.f); }
private:
    float* m_blocks;
};

} // namespace

std::unique_ptr<Module> makeInstantBreak() { return std::make_unique<InstantBreak>(); }
std::unique_ptr<Module> makeReach() { return std::make_unique<Reach>(); }

} // namespace pc::features
