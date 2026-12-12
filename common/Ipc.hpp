#pragma once
// Launcher <-> client channel: a local named pipe per game process (message mode, JSON text).
//
// Requests (launcher -> client):
//   {"cmd":"state"}                                    -> the full state (features, mode, diagnostics)
//   {"cmd":"toggle","id":"move.fly","on":true}
//   {"cmd":"setting","id":"move.fly","key":"speed","value":12}
//   {"cmd":"bind","id":"move.fly","vk":70}             (0 = no key)
//   {"cmd":"theme","accent":[r,g,b],"hudBg":0.4,"scale":1.0}
//   {"cmd":"hudEdit","on":true} / {"cmd":"resetHud"}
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
