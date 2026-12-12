#pragma once
// Launcher <-> client channel: a local named pipe per game process (message mode, JSON text).
//
// Requests (launcher -> client); docs/dev/pipe-protocol.md has every field:
//   {"cmd":"state"}                                    -> the full state (features, mode, diagnostics)
//   {"cmd":"toggle","id":"move.fly","on":true}
//   {"cmd":"setting","id":"move.fly","key":"speed","value":12}
//   {"cmd":"bind","id":"move.fly","vk":70}             (0 = no key)
//   {"cmd":"action","id":"view.addwaypoint"}           (press a one-shot feature)
//   {"cmd":"favourite","id":"move.fly","on":true}
//   {"cmd":"theme","hudBg":0.4,"scale":1.0,...}         (every field optional; "accent":[r,g,b] too)
//   {"cmd":"hudEdit","on":true} / {"cmd":"resetHud"}   (the in-game layout editor / every HUD item back home)
//   {"cmd":"hud.set","id":"hud.fps","x":0.01,"y":0.1} / {"cmd":"hud.reset","id":"hud.fps"}
//   {"cmd":"rules.add","match":"...","name":"...","features":["*"]} / {"cmd":"rules.remove","index":0} / {"cmd":"rules.reset"}
//   {"cmd":"waypoints.set","key":"world:...","list":[{"name":"...","pos":[x,y,z],"colour":[r,g,b]}]}
// Every command is checked again inside the game: the mode gate decides, never the launcher.
#include <string>
#include <windows.h>

namespace pc::ipc {

inline std::wstring pipeName(DWORD pid) { return L"\\\\.\\pipe\\ParasiteClient_" + std::to_wstring(pid); }
constexpr DWORD kMaxMessage = 4u << 20;
// The launcher (WPF) can't choose its window class, so the client finds it by title and process name.
constexpr const wchar_t* kLauncherWindowTitle = L"Parasite Client";
constexpr const wchar_t* kLauncherExe = L"ParasiteLauncher.exe";

} // namespace pc::ipc
