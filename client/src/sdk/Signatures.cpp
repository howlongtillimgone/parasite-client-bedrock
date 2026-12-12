#include "pch.hpp"
#include "sdk/Signatures.hpp"
#include "core/GameInfo.hpp"
#include "Json.hpp"
#include "core/Log.hpp"
#include "core/Paths.hpp"

#include <fstream>
#include <sstream>

#include "libhat/scanner.hpp"
#include "libhat/signature.hpp"

namespace pc::sdk::sigs {
namespace {

std::vector<Entry> g_entries;

struct BuiltIn { Id id; const char* name; const char* pattern; int offset = 0; };
// 1.26.70.3 - verified unique with tools/re/sigcheck.py
constexpr BuiltIn kBuiltIn[] = {
    { Id::PlayerTickWorld, "Player::tickWorld",
      "55 41 57 41 56 41 55 41 54 56 57 53 48 81 EC 28 02 00 00 48 8D AC 24 80 00 00 00 44 0F 29 95 90 01 00 00" },
    { Id::ServerLevelSubTick, "ServerLevel::_subTick",
      "55 41 57 41 56 56 57 53 48 81 EC F8 00 00 00 48 8D AC 24 80 00 00 00 48 C7 45 70 FE FF FF FF 48 89 CF 8B 05" },
    { Id::ClientRequestLeaveGame, "ClientInstance::requestLeaveGame",
      "55 41 56 56 57 53 48 81 EC 00 01 00 00 48 8D AC 24 80 00 00 00 48 C7 45 78 FE FF FF FF 44 89 C3 89 D6" },
    { Id::PreRenderUpdate, "LevelRendererPlayer::preRenderUpdate",
      "55 41 57 41 56 41 55 41 54 56 57 53 48 81 EC E8 00 00 00 48 8D AC 24 80 00 00 00 48 C7 45 60 FE FF FF FF 4C 89 C3 49 89 D6 48 89 CF 8B 05 ?? ?? ?? ?? 8B 0D ?? ?? ?? ?? 65 48 8B 14 25 58 00 00 00 48 8B 0C CA 3B 81 04 00 00 00 0F 8F ?? ?? ?? ?? 48 8D 0D ?? ?? ?? ?? 48 89 4D E8" },
    { Id::GmContinueDestroy, "GameMode::continueDestroyBlock",
      "55 41 57 41 56 41 55 41 54 56 57 53 48 81 EC D8 00 00 00 48 8D AC 24 80 00 00 00 0F 29 7D 40 0F 29 75 30 48 C7 45 28 FE FF FF FF 4D 89 CF" },
    { Id::GmGetPickRange, "GameMode::getPickRange",
      "56 57 48 83 EC 28 8B 02 83 F8 01" },
    { Id::ItemGetDamageValue, "ItemStackBase::getDamageValue",
      "56 57 48 83 EC 38 48 8B 05 ?? ?? ?? ?? 48 31 E0 48 89 44 24 30 48 8B 41 08 48 85 C0 74 5C" },
    { Id::CamGetFov, "LevelRendererPlayer::getFov",
      "56 57 53 48 83 EC 60 44 0F 29 44 24 50 0F 29 7C 24 40 0F 29 74 24 30 44 89 C3 0F 28 F1" },
    { Id::CamGetPerspective, "VanillaCameraAPI::getPlayerViewPerspective",
      "48 83 EC 28 48 8B 49 08 48 8B 01 48 8B 80 A8 04 00 00 FF 15 ?? ?? ?? ?? 48 8B 08 48 8B 91 B0 03 00 00" },
    { Id::CamUpdatePlayer, "VanillaCamera::updatePlayerFromCamera",
      "41 57 41 56 41 55 41 54 56 57 55 53 48 81 EC D8 00 00 00 44 0F 29 94 24 C0 00 00 00 44 0F 29 8C 24 B0 00 00 00 44 0F 29 84 24 A0 00 00 00 0F 29 BC 24 90 00 00 00 0F 29 B4 24 80 00 00 00 4C 89 C6" },
    { Id::CamApplyLook, "CameraDirectLook::applyLook",
      "56 57 53 48 83 EC 70 44 0F 29 54 24 60 44 0F 29 4C 24 50 44 0F 29 44 24 40 0F 29 7C 24 30 0F 29 74 24 20 48 89 D6 48 89 CF F3 0F 10 42 08" },
    { Id::CamHurtBob, "CameraBob::applyHurtBob",
      "41 57 41 56 56 57 53 48 81 EC D0 00 00 00 44 0F 29 A4 24 C0 00 00 00" },
    { Id::CamViewBob, "CameraBob::applyViewBob",
      "41 57 41 56 56 57 53 48 81 EC E0 00 00 00 44 0F 29 AC 24 D0 00 00 00" },
    { Id::TimeOfDayOverworld, "OverworldDimension::getTimeOfDay",
      "48 63 C2 48 69 C8 F1 19 76 05 48 89 CA 48 C1 EA 3F 48 C1 F9 29 01 D1 69 C9 C0 5D 00 00 29 C8 F3 0F 2A C0 F3 0F 58 C2" },
    { Id::TimeOfDayGeneric, "Dimension::getTimeOfDay",
      "80 B9 3C 05 00 00 01 75 2C" },
    { Id::WeatherTick, "Weather::tick",
      "56 48 83 EC 20 48 8B 41 58 80 B8 00 01 00 00 01" },
    { Id::FogOverworld, "OverworldDimension::getBrightnessDependentFogColor",
      "48 89 D0 41 0F 10 00 0F 11 02 F3 0F 10 05" },
    { Id::FogGeneric, "Dimension::getBrightnessDependentFogColor",
      "48 89 D0 41 0F 10 00 0F 11 02 C3" },
    { Id::ChatDisplayMessage, "GuiData::_displayMessage",
      "55 41 57 41 56 41 55 41 54 56 57 53 48 81 EC A8 04 00 00 48 8D AC 24 80 00 00 00 0F 29 B5 10 04 00 00 48 C7 85 08 04 00 00 FE FF FF FF 44 89 85 A4 02 00 00" },
    { Id::ChatCreateChat, "TextPacket::createChat",
      "C6 44 24 20 00 4C 8D 45 F0 4C 8D 4D 50 48 8B 4D 70 B2 01", -933 },
    { Id::ChatRunCommand, "ClientCommandRunner::execute",
      "55 41 57 41 56 41 54 56 57 53 48 81 EC 80 01 00 00 48 8D AC 24 80 00 00 00 48 C7 85 F8 00 00 00 FE FF FF FF 48 89 CE 48 8B 02" },
    { Id::ChatDeathInfo, "ClientNetworkHandler::handle(DeathInfoPacket)",
      "55 41 56 56 57 53 48 83 EC 70 48 8D 6C 24 70 48 C7 45 F8 FE FF FF FF 4C 89 C7 48 8B 49 60" },
    { Id::ChatLocalMessage, "LocalPlayer::displayClientMessage",
      "55 56 48 83 EC 58 48 8D 6C 24 50 48 C7 45 00 FE FF FF FF 4C 89 45 F8 48 89 D6" },
    { Id::MinecraftGameUpdate, "MinecraftGame::update",
      "55 41 56 56 57 53 48 81 EC C0 00 00 00 48 8D AC 24 80 00 00 00 48 C7 45 38 FE FF FF FF 48 89 CF 8B 05" },
    { Id::ChatSendGlobal, "Social::Chat::sendGlobalChat",
      "55 56 57 53 48 81 EC F8 00 00 00 48 8D AC 24 80 00 00 00 48 C7 45 70 FE FF FF FF 48 8B 01" },
    { Id::ChatScreenSend, "ScreenModel::sendChatMessage",
      "55 41 57 41 56 41 55 41 54 56 57 53 48 81 EC 28 03 00 00 48 8D AC 24 80 00 00 00 48 C7 85 A0 02 00 00 FE FF FF FF 48 89 95 88 02 00 00" },
    // Round 2 (tools/re/FINDINGS-4-*.md, sigs-1.26.70-{gameplay,ui,render,items}.json), each checked with sigcheck.py
    { Id::GmContinueBuild, "GameMode::continueBuildBlock",
      "55 41 57 41 56 41 55 41 54 56 57 53 48 81 EC 28 01 00 00 48 8D AC 24 80 00 00 00 44 0F 29 85 90 00 00 00 0F 29 BD 80 00 00 00 0F 29 75 70 48 C7 45 68 FE FF FF FF 45 89 CE" },
    { Id::GmUseItem, "GameMode::useItem",
      "55 41 57 41 56 41 55 41 54 56 57 53 48 81 EC 08 01 00 00 48 8D AC 24 80 00 00 00 48 C7 85 80 00 00 00 FE FF FF FF 45 89 CE 4D 89 C7" },
    { Id::PlayerCompleteUsingItem, "Player::completeUsingItem",
      "55 41 57 41 56 41 55 41 54 56 57 53 48 81 EC 88 03 00 00 48 8D AC 24 80 00 00 00 48 C7 85 00 03 00 00 FE FF FF FF 48 89 CE 8B 05" },
    { Id::ItemStackCopy, "ItemStack::ItemStack(copy)",
      "56 57 48 83 EC 28 48 89 D6 48 89 CF E8 ?? ?? ?? ?? 48 8D 05 ?? ?? ?? ?? 48 89 07 48 8D 87 80 00 00 00" },
    { Id::ServerPlayerKnockback, "ServerPlayer::knockback",
      "56 48 83 EC 30 48 89 CE F3 0F 10 44 24 60 48 8B 44 24 68 48 89 44 24 28 F3 0F 11 44 24 20 E8 ?? ?? ?? ?? 48 83 C6 08 48 89 F1" },
    { Id::ActorGetStatusFlag, "Actor::getStatusFlag",
      "4C 8B 41 08 8B 41 10 49 8B 48 48 4D 8B 48 50 49 29 C9 49 C1 E9 03 41 FF C9 41 81 E1 F3 26 74 C6" },
    { Id::InventorySelectSlot, "PlayerInventory::selectSlot",
      "55 41 57 41 56 41 54 56 57 53 48 81 EC 80 02 00 00 48 8D AC 24 80 00 00 00 48 C7 85 F8 01 00 00 FE FF FF FF 45 84 C0" },
    { Id::GuiAddToMessageList, "GuiData::_addToMessageList",
      "55 41 57 41 56 41 55 41 54 56 57 53 48 81 EC B8 01 00 00 48 8D AC 24 80 00 00 00 48 C7 85 30 01 00 00 FE FF FF FF 44 89 85 EC 00 00 00" },
    { Id::StringAssignCStr, "std::string::assign(const char*)",
      "56 57 53 48 83 EC 20 48 89 D7 48 89 CE 48 89 D1 E8 ?? ?? ?? ?? 48 8B 4E 18" },
    { Id::ChatEntryDtor, "ChatMessageEntry::~ChatMessageEntry",
      "56 48 83 EC 30 48 89 CE 48 8B 81 F0 00 00 00 48 83 F8 10 72 38 48 8B 8E D8 00 00 00 48 8D 50 01 48 81 FA 00 10 00 00 72 1F 4C 8B 41 F8 48 83 C1 F8 4C 29 C1 48 83 F9 20 0F 83 ?? ?? ?? ?? 48 83 C0 28 48 89 C2 4C 89 C1 E8 ?? ?? ?? ?? 48 C7 86 E8 00 00 00 00 00 00 00 48 C7 86 F0 00 00 00 0F 00 00 00 C6 86 D8 00 00 00 00 80 BE D0 00 00 00 01" },
    { Id::HudTick, "HudScreenController::tick",
      "55 41 57 41 56 41 55 41 54 56 57 53 48 81 EC B8 03 00 00 48 8D AC 24 80 00 00 00 44 0F 29 85 20 03 00 00" },
    { Id::HudSidebarVisible, "HudSidebar::isSidebarVisible",
      "56 48 83 EC 20 48 89 CE 48 8B 81 F0 0B 00 00 48 8B 48 48" },
    { Id::ScreenSetupAndRender, "ScreenView::setupAndRender",
      "55 41 57 41 56 41 55 41 54 56 57 53 B8 48 12 00 00 E8 ?? ?? ?? ?? 48 29 C4 48 8D AC 24 80 00 00 00 44 0F 29 8D B0 11 00 00" },
    { Id::UiMarkPositionDirty, "UIControl::_markPositionDirty",
      "56 57 48 83 EC 28 80 49 18 01" },
    { Id::UiUpdateCachedPosition, "UIControl::_updateCachedPosition",
      "55 56 57 48 83 EC 50 48 8D 6C 24 50 0F 29 75 F0 48 C7 45 E8 FE FF FF FF 48 89 CE 0F 57 F6" },
    { Id::UiSetVisible, "UIControl::setVisible",
      "55 41 57 41 56 56 57 53 48 83 EC 78 48 8D 6C 24 70 48 C7 45 00 FE FF FF FF 48 89 CE 0F B6 41 18" },
    { Id::CscTick, "ContainerScreenController::tick",
      "55 41 57 41 56 41 55 41 54 56 57 53 48 81 EC C8 00 00 00 48 8D AC 24 80 00 00 00 0F 29 75 30 48 C7 45 28 FE FF FF FF 48 89 CE 48 8D B9 F8 11 00 00" },
    { Id::CscTakeAll, "ContainerScreenController::_handleTakeAll",
      "55 41 57 41 56 41 54 56 57 53 48 83 EC 70 48 8D 6C 24 70 48 C7 45 F8 FE FF FF FF 44 89 C7 48 89 D3 48 89 CE 48 8B 01 48 8B 80 38 01 00 00 FF 15 ?? ?? ?? ?? 84 C0 0F 84 ?? ?? ?? ?? 48 83 BE 58 10 00 00 00 74 5B 83 BE 68 10 00 00 FF 74 52 4C 8D B6 20 10 00 00 4C 8B BE 20 10 00 00 4C 8B A6 28 10 00 00 4D 39 E7 74 29 0F 1F 80 00 00 00 00 4C 89 F9 E8 ?? ?? ?? ?? 49 81 C7 C0 00 00 00 4D 39 E7 75 EC 48 8B 86 20 10 00 00 48 89 86 28 10 00 00 48 8B 8E C0 12 00 00 4C 89 F2 E8 ?? ?? ?? ?? 48 8B 06 48 8B 80 D0 01 00 00 48 8D 55 E8 48 89 F1 FF 15 ?? ?? ?? ?? 4C 8B B6 C0 12 00 00 4C 8D 7D C0 4C 89 F9 48 89 DA 41 89 F8 E8 ?? ?? ?? ?? 48 8B 55 E8 49 8B 06 48 8B 40 60" },
    { Id::CscPlaceAll, "ContainerScreenController::_handlePlaceAll",
      "55 41 57 41 56 41 54 56 57 53 48 81 EC F0 00 00 00 48 8D AC 24 80 00 00 00 48 C7 45 68 FE FF FF FF 44 89 C7" },
    { Id::CscPlaceOne, "ContainerScreenController::_handlePlaceOne",
      "55 41 57 41 56 41 54 56 57 53 48 83 EC 70 48 8D 6C 24 70 48 C7 45 F8 FE FF FF FF 44 89 C7 48 89 D3 48 89 CE 48 8B 01 48 8B 80 38 01 00 00 ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? 48 8B 55 E8 49 8B 06 48 8B 40 68" },
    { Id::CscHovered, "ContainerScreenController::_onContainerSlotHovered",
      "41 57 41 56 56 57 53 48 83 EC 60 44 89 C7" },
    { Id::CamGetActive, "Camera::getActiveCameraComponent",
      "55 56 57 53 48 83 EC 58 48 8D 6C 24 50 48 C7 45 00 FE FF FF FF 48 8B 01 48 8B 80 68 04 00 00" },
    { Id::RenderLevelPrep, "GameRenderer::renderLevelPrep",
      "55 41 57 41 56 41 55 41 54 56 57 53 48 81 EC 28 06 00 00 48 8D AC 24 80 00 00 00 44 0F 29 8D 90 05 00 00" },
    { Id::RenderHitSelect, "LevelRendererPlayer::renderHitSelect",
      "41 57 41 56 56 57 55 53 48 83 EC 48 4D 89 CE 4C 89 C6" },
    { Id::RenderMeshLambda, "MeshHelpers::renderMeshImmediately(lambda)",
      "55 41 57 41 56 41 54 56 57 53 48 81 EC 40 04 00 00 48 8D AC 24 80 00 00 00 48 C7 85 B8 03 00 00 FE FF FF FF 80 BA 55 02 00 00 00" },
    { Id::RenderMesh, "MeshHelpers::renderMeshImmediately",
      "55 41 56 56 57 53 48 81 EC 40 04 00 00 48 8D AC 24 80 00 00 00 48 C7 85 B8 03 00 00 FE FF FF FF 80 BA 55 02 00 00 00 0F 85 ?? ?? ?? ?? 4D 89 CE 48 89 D6 48 89 CF 4C 89 C3 E8" },
    { Id::OutlineEdgeBuilder, "OutlineEdgeBuilder",
      "56 57 53 48 81 EC 10 01 00 00 44 0F 29 BC 24 00 01 00 00 44 0F 29 B4 24 F0 00 00 00 44 0F 29 AC 24 E0 00 00 00 44 0F 29 A4 24 D0 00 00 00 44 0F 29 9C 24 C0 00 00 00 44 0F 29 94 24 B0 00 00 00 44 0F 29 8C 24 A0 00 00 00 44 0F 29 84 24 90 00 00 00 0F 29 BC 24 80 00 00 00 0F 29 74 24 70 4C 89 C6" },
    { Id::HurtColourLoad, "HurtColour.defaultLoad",
      "0F 28 35 ?? ?? ?? ?? 0F 28 3D ?? ?? ?? ?? EB 32" },
    { Id::ItemInHandRender, "ItemInHandRenderer::render",
      "55 41 57 41 56 41 55 41 54 56 57 53 48 81 EC 68 02 00 00 48 8D AC 24 80 00 00 00 44 0F 29 A5 D0 01 00 00 44 0F 29 9D C0 01 00 00 44 0F 29 95 B0 01 00 00 44 0F 29 8D A0 01 00 00 44 0F 29 85 90 01 00 00 0F 29 BD 80 01 00 00 0F 29 B5 70 01 00 00 48 C7 85 68 01 00 00 FE FF FF FF 44 88 8D FF 00 00 00" },
    { Id::RenderItem, "ItemInHandRenderer::renderItem",
      "55 41 57 41 56 41 55 41 54 56 57 53 48 81 EC 18 02 00 00 48 8D AC 24 80 00 00 00 44 0F 29 95 80 01 00 00 44 0F 29 8D 70 01 00 00 44 0F 29 85 60 01 00 00 0F 29 BD 50 01 00 00 0F 29 B5 40 01 00 00 48 C7 85 38 01 00 00 FE FF FF FF 4C 89 CE" },
    { Id::SwingDuration, "Mob::getCurrentSwingDuration",
      "56 57 53 48 83 EC 20 89 D3 48 89 CE BA 03 00 00 00" },
    { Id::MobUpdateAttackAnim, "Mob::updateAttackAnim",
      "56 48 83 EC 20 80 B9 75 04 00 00 00 74 3B FF 81 48 04 00 00 0F B6 91 74 04 00 00 48 89 CE E8 ?? ?? ?? ?? 48 89 F1 8B 96 48 04 00 00 39 C2 7D 12 85 C0 74 1F F3 0F 2A C2 F3 0F 2A C8 F3 0F 5E C1 EB 14 C6 81 75 04 00 00 00 C7 81 48 04 00 00 00 00 00 00 0F 57 C0 F3 0F 11 81 44 04 00 00 48 83 C4 20 5E E9 ?? ?? ?? ?? CC CC CC CC CC CC CC CC 55" },
    { Id::LocalUpdateAttackAnim, "LocalPlayer::updateAttackAnim",
      "56 48 83 EC 20 48 89 CE E8 ?? ?? ?? ?? 80 BE 75 04 00 00 00" },
    { Id::ItemActorRenderCopy, "ItemActorRenderer::renderStackCopy",
      "55 41 57 41 56 41 55 41 54 56 57 53 48 81 EC B8 00 00 00 48 8D AC 24 80 00 00 00 0F 29 7D 20 0F 29 75 10 48 C7 45 08 FE FF FF FF 4C 89 C3 48 89 D6" },
    { Id::ParticleAdd, "ParticleListener::addParticle",
      "55 41 57 41 56 41 55 41 54 56 57 53 48 81 EC 48 01 00 00 48 8D AC 24 80 00 00 00 0F 29 BD B0 00 00 00 0F 29 B5 A0 00 00 00 48 C7 85 98 00 00 00 FE FF FF FF 48 8B 71 20" },
    { Id::ParticleRenderNew, "ParticleRenderer::render(new)",
      "41 57 41 56 41 55 41 54 56 57 55 53 48 83 EC 58 4C 89 4C 24 28 4C 89 C7 48 89 D3" },
    { Id::ParticleRenderOld, "ParticleRenderer::render(old)",
      "55 41 56 56 57 53 48 81 EC 80 00 00 00 48 8D AC 24 80 00 00 00 48 C7 45 F8 FE FF FF FF 4C 89 C6 49 89 D6" },
    { Id::RenderSky, "LevelRendererCamera::renderSky",
      "55 41 57 41 56 41 55 41 54 56 57 53 48 81 EC 38 04 00 00 48 8D AC 24 80 00 00 00 44 0F 29 BD A0 03 00 00 44 0F 29 B5 90 03 00 00 44 0F 29 AD 80 03 00 00 44 0F 29 A5 70 03 00 00 44 0F 29 9D 60 03 00 00 44 0F 29 95 50 03 00 00 44 0F 29 8D 40 03 00 00 44 0F 29 85 30 03 00 00 66 0F 7F BD 20 03 00 00" },
    { Id::RenderWeather, "WeatherRenderer::render",
      "55 41 57 41 56 41 55 41 54 56 57 53 48 81 EC 38 04 00 00 48 8D AC 24 80 00 00 00 44 0F 29 BD A0 03 00 00 44 0F 29 B5 90 03 00 00 44 0F 29 AD 80 03 00 00 44 0F 29 A5 70 03 00 00 44 0F 29 9D 60 03 00 00 44 0F 29 95 50 03 00 00 44 0F 29 8D 40 03 00 00 44 0F 29 85 30 03 00 00 0F 29 BD 20 03 00 00" },
    { Id::RenderEntitiesBatched, "BatchedActorRenderer::render",
      "55 41 57 41 56 41 54 56 57 53 48 81 EC F0 01 00 00 48 8D AC 24 80 00 00 00 48 C7 85 68 01 00 00 FE FF FF FF 48 89 D6 4D 85 C9" },
    { Id::RenderEntitiesDispatch, "ActorRenderDispatcher::renderBatched",
      "55 41 57 41 56 41 55 41 54 56 57 53 48 81 EC 28 05 00 00 48 8D AC 24 80 00 00 00 44 0F 29 BD 90 04 00 00 44 0F 29 B5 80 04 00 00 44 0F 29 AD 70 04 00 00 44 0F 29 A5 60 04 00 00 44 0F 29 9D 50 04 00 00 44 0F 29 95 40 04 00 00 44 0F 29 8D 30 04 00 00 44 0F 29 85 20 04 00 00 0F 29 BD 10 04 00 00 0F 29 B5 00 04 00 00 48 C7 85 F8 03 00 00 FE FF FF FF 48 8B 71 18" },
    { Id::SetupRenderCamera, "LevelRendererPlayer::setupRenderCamera",
      "41 57 41 56 41 54 56 57 53 48 81 EC E8 00 00 00 44 0F 29 9C 24 D0 00 00 00" },
};

void loadOverrides() {
    const auto file = paths::dataDir() / L"sigs" / (toWide(game::info().version) + L".json");
    std::ifstream f(file, std::ios::binary);
    if (!f) return;
    std::stringstream ss; ss << f.rdbuf();
    std::string err;
    auto v = json::parse(ss.str(), &err);
    if (!v) { log::warn("Signature override {} unreadable: {}", toUtf8(file.wstring()), err); return; }
    const json::Value* sigs = v->find("sigs");
    if (!sigs || !sigs->object()) return;
    for (auto& e : g_entries) {
        if (const json::Value* s = sigs->find(e.name); s && s->find("pattern")) {
            e.pattern = s->find("pattern")->asString(e.pattern);
            e.fromOverride = true;
            log::info("Signature {} taken from {}", e.name, toUtf8(file.filename().wstring()));
        }
    }
}

} // namespace

void scanAll() {
    g_entries.clear();
    for (const auto& b : kBuiltIn) g_entries.push_back({ b.id, b.name, b.pattern, b.offset });
    loadOverrides();

    const auto& gi = game::info();
    const auto* begin = reinterpret_cast<const std::byte*>(gi.textBegin);
    const auto* end = reinterpret_cast<const std::byte*>(gi.textEnd);
    if (!begin || end <= begin) { log::error("Signatures: game .text section not found"); return; }

    const auto t0 = GetTickCount64();
    // Each pattern scans the whole .text twice (to make sure it's unique), so they run side by side.
    auto scanOne = [&](Entry& e) {
        auto parsed = hat::parse_signature(e.pattern);
        if (!parsed.has_value()) { e.detail = "bad pattern"; return; }
        const hat::signature sig = parsed.value();
        const auto first = hat::find_pattern(begin, end, hat::signature_view{ sig });
        if (!first.has_result()) { e.detail = "not found in this game version"; return; }
        // A pattern must match exactly once, or we can't trust it.
        const auto second = hat::find_pattern(first.get() + 1, end, hat::signature_view{ sig });
        if (second.has_result()) { e.detail = "matches more than once"; return; }
        e.address = reinterpret_cast<uintptr_t>(first.get()) + e.offset;
        e.found = true;
        e.detail = std::format("+0x{:X}{}", e.address - gi.base, e.fromOverride ? " (override)" : "");
    };
    std::atomic<size_t> next{0};
    const unsigned workers = std::clamp(std::thread::hardware_concurrency(), 1u, 8u);
    std::vector<std::thread> pool;
    for (unsigned w = 0; w < workers; ++w)
        pool.emplace_back([&] { for (size_t i; (i = next++) < g_entries.size();) scanOne(g_entries[i]); });
    for (auto& t : pool) t.join();
    int found = 0;
    for (auto& e : g_entries) {
        if (e.found) ++found;
        log::info("Signature {}: {}", e.name, e.found ? e.detail : "MISSING - " + e.detail);
    }
    log::info("Signatures: {}/{} found in {} ms", found, g_entries.size(), GetTickCount64() - t0);
}

uintptr_t get(Id id) {
    for (const auto& e : g_entries) if (e.id == id) return e.found ? e.address : 0;
    return 0;
}

const std::vector<Entry>& entries() { return g_entries; }

} // namespace pc::sdk::sigs
