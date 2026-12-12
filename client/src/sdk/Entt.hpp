#pragma once
#include <cstddef>
#include <cstdint>

// Direct, read-only access to the game's EnTT registry (layout in tools/re/FINDINGS.md).
// Every function is exception-safe (SEH) and returns 0 / false / -1 if anything looks wrong.
namespace pc::sdk::entt {

constexpr uint32_t typeId(const char* name) {
    uint32_t h = 2166136261u;
    while (*name) { h ^= static_cast<uint8_t>(*name++); h *= 16777619u; }
    return h;
}

// Component ids (FNV-1a-32 of the bare type name).
namespace ids {
    constexpr uint32_t LocalPlayer = typeId("LocalPlayerComponent");
    constexpr uint32_t ServerPlayer = typeId("ServerPlayerComponent");
    constexpr uint32_t RemotePlayer = typeId("RemotePlayerComponent");
    constexpr uint32_t Player = typeId("PlayerComponent");
    constexpr uint32_t StateVector = typeId("StateVectorComponent");
    constexpr uint32_t ActorOwner = typeId("ActorOwnerComponent");
    constexpr uint32_t ActorRotation = typeId("ActorRotationComponent");
    constexpr uint32_t FallDistance = typeId("FallDistanceComponent");
    constexpr uint32_t MaxAutoStep = typeId("MaxAutoStepComponent");
    constexpr uint32_t OnGroundFlag = typeId("OnGroundFlagComponent");
    constexpr uint32_t ActorUniqueID = typeId("ActorUniqueIDComponent");
    constexpr uint32_t AABBShape = typeId("AABBShapeComponent");
    constexpr uint32_t ActorGameType = typeId("ActorGameTypeComponent");
}
static_assert(ids::StateVector == 0x1B5D5238, "FNV-1a check");
static_assert(ids::LocalPlayer == 0xACB47B38, "FNV-1a check");

constexpr uint32_t kIndexMask = 0x3FFFF;
constexpr uint32_t kVersionMask = 0xFFFC0000;

uintptr_t findPool(uintptr_t registry, uint32_t typeId);        // 0 if the registry has no such pool
bool contains(uintptr_t pool, uint32_t entity);
void* get(uintptr_t pool, uint32_t entity, size_t elementSize); // pointer to the component, or nullptr
int liveCount(uintptr_t pool);                                  // entities in the pool, -1 on error
// Copies up to `max` live entity ids from the pool; returns how many.
int entities(uintptr_t pool, uint32_t* out, int max);

// Convenience: component pointer for (registry, entity), nullptr if missing.
inline void* component(uintptr_t registry, uint32_t entity, uint32_t typeId, size_t elementSize) {
    const uintptr_t pool = findPool(registry, typeId);
    return pool ? get(pool, entity, elementSize) : nullptr;
}
inline bool has(uintptr_t registry, uint32_t entity, uint32_t typeId) {
    const uintptr_t pool = findPool(registry, typeId);
    return pool && contains(pool, entity);
}

// Raw protected memory reads.
bool safeRead(const void* src, void* dst, size_t n);
template <class T> bool read(uintptr_t addr, T& out) { return safeRead(reinterpret_cast<const void*>(addr), &out, sizeof(T)); }

} // namespace pc::sdk::entt
