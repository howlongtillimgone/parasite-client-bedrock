#pragma once
#include <cstdint>
#include <string>
#include <vector>

// Byte-pattern signatures for game functions. Built-in patterns are for 1.26.71.1 (tools/re/sigs-1.26.71.json);
// data\sigs\<game version>.json can replace the pattern of a signature that is already built in (not its offset)
// without rebuilding the client; new names in it are ignored.
namespace pc::sdk::sigs {

enum class Id {
    PlayerTickWorld,          // Player::tickWorld (base, called for client and server players)
    ServerLevelSubTick,       // ServerLevel::_subTick (only while a local in-game server runs)
    ClientRequestLeaveGame,   // ClientInstance::requestLeaveGame
    PreRenderUpdate,          // LevelRendererPlayer::preRenderUpdate (camera origin + frustum each frame)
    GmContinueDestroy,        // GameMode::continueDestroyBlock (destroy progress at GameMode+0x24)
    GmGetPickRange,           // GameMode::getPickRange
    ItemGetDamageValue,       // ItemStackBase::getDamageValue (tools/re/FINDINGS-3-items.md)
    CamGetFov,               // LevelRendererPlayer::getFov (FINDINGS-3-camera.md)
    CamGetPerspective,       // VanillaCameraAPI::getPlayerViewPerspective (FINDINGS-3-camera.md)
    CamUpdatePlayer,         // VanillaCamera::updatePlayerFromCamera (FINDINGS-3-camera.md)
    CamApplyLook,            // CameraDirectLook::applyLook (FINDINGS-3-camera.md)
    CamHurtBob,              // CameraBob::applyHurtBob (FINDINGS-3-camera.md)
    CamViewBob,              // CameraBob::applyViewBob (FINDINGS-3-camera.md)
    TimeOfDayOverworld,      // OverworldDimension::getTimeOfDay (FINDINGS-3-camera.md)
    TimeOfDayGeneric,        // Dimension::getTimeOfDay (FINDINGS-3-camera.md)
    WeatherTick,             // Weather::tick (FINDINGS-3-camera.md)
    FogOverworld,            // OverworldDimension::getBrightnessDependentFogColor (FINDINGS-3-camera.md)
    FogGeneric,              // Dimension::getBrightnessDependentFogColor (FINDINGS-3-camera.md)
    ChatDisplayMessage,      // GuiData::_displayMessage (FINDINGS-3-chat.md)
    ChatCreateChat,          // TextPacket::createChat (FINDINGS-3-chat.md)
    ChatRunCommand,          // ClientCommandRunner::execute (FINDINGS-3-chat.md)
    ChatDeathInfo,           // ClientNetworkHandler::handle(DeathInfoPacket) (FINDINGS-3-chat.md)
    ChatLocalMessage,        // LocalPlayer::displayClientMessage (FINDINGS-3-chat.md)
    MinecraftGameUpdate,      // MinecraftGame::update (virtual, every frame): `this` owns the managed chat client
    ChatSendGlobal,           // Social::Chat::sendGlobalChat(NonOwnerPointer<ManagedChatClient> const&, IClientInstance&, std::string const&)
    ChatScreenSend,           // ScreenModel::sendChatMessage(ScreenModel*, std::string const&): what pressing Enter in chat calls
    GmContinueBuild,          // GameMode::continueBuildBlock (slot 7): fast place (FINDINGS-4-gameplay.md)
    GmUseItem,                // GameMode::useItem (click air, not virtual): auto-eat
    PlayerCompleteUsingItem,  // Player::completeUsingItem: finish eating at once
    ItemStackCopy,            // ItemStack copy constructor
    ServerPlayerKnockback,    // ServerPlayer::knockback: no knockback
    ActorGetStatusFlag,       // Actor::getStatusFlag(EntityContext const&, int): sneaking, gliding, swimming...
    InventorySelectSlot,      // PlayerInventory::selectSlot(int, ContainerID)
    GuiAddToMessageList,      // GuiData::_addToMessageList: chat timestamps (FINDINGS-4-ui.md)
    StringAssignCStr,         // the game's std::string::assign(const char*) (its own allocator)
    ChatEntryDtor,            // chat history entry destructor: clear chat
    HudTick,                  // HudScreenController::tick: chat refresh after a clear
    HudSidebarVisible,        // isSidebarVisible: clear scoreboard
    ScreenSetupAndRender,     // ScreenView::setupAndRender: movable vanilla HUD
    UiMarkPositionDirty,      // UIControl::_markPositionDirty
    UiUpdateCachedPosition,   // UIControl::_updateCachedPosition
    UiSetVisible,             // UIControl::setVisible
    CscTick,                  // ContainerScreenController::tick: inventory hotkeys
    CscTakeAll,               // ContainerScreenController::_handleTakeAll
    CscPlaceAll,              // ContainerScreenController::_handlePlaceAll
    CscPlaceOne,              // ContainerScreenController::_handlePlaceOne
    CscHovered,               // ContainerScreenController::_onContainerSlotHovered
    CamGetActive,             // getActiveCameraComponent(IClientInstance*): freecam (FINDINGS-4-render.md)
    RenderLevelPrep,          // GameRenderer::renderLevelPrep: reads the camera position each frame
    RenderHitSelect,          // LevelRendererPlayer::renderHitSelect: block outline
    RenderMeshLambda,         // renderMeshImmediately (lambda): classic outline draw
    RenderMesh,               // renderMeshImmediately: overlay outline draw
    OutlineEdgeBuilder,       // OutlineEdgeBuilder: classic outline thickness
    HurtColourLoad,           // movaps xmm6,[hurt colour] in the batched entity renderer: hurt colour
    ItemInHandRender,         // ItemInHandRenderer::render: first-person hand
    RenderItem,               // ItemInHandRenderer::renderItem: view model, item physics
    SwingDuration,            // Mob::getCurrentSwingDuration: swing speed
    MobUpdateAttackAnim,      // Mob::updateAttackAnim (caller check for swing speed)
    LocalUpdateAttackAnim,    // LocalPlayer::updateAttackAnim (caller check for swing speed)
    ItemActorRenderCopy,      // ItemActorRenderer stack copy -> renderItem (caller check for item physics)
    ParticleAdd,              // ParticleListener::addParticle: particle multiplier
    ParticleRenderNew,        // particle renderer (new)
    ParticleRenderOld,        // particle renderer (old)
    RenderSky,                // LevelRendererCamera::renderSky
    RenderWeather,            // WeatherRenderer::render
    RenderEntitiesBatched,    // BatchedActorRenderer::render
    RenderEntitiesDispatch,   // ActorRenderDispatcher::renderBatched
    SetupRenderCamera,        // LevelRendererPlayer::setupRenderCamera: the drawn camera position (FINDINGS-5-freecam.md)
    Count
};

struct Entry {
    Id id;
    std::string name;
    std::string pattern;
    int offset = 0;                   // added to the match (patterns found inside a function)
    uintptr_t address = 0;
    bool found = false;
    bool fromOverride = false;
    std::string detail;
};

void scanAll();                       // scans .text of the game; safe to call once at start
uintptr_t get(Id id);                 // 0 if not found
const std::vector<Entry>& entries();

} // namespace pc::sdk::sigs
