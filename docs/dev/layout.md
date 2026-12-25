# Project layout

An annotated map of the repository: the top levels, plus the files you're most likely to open. Generated and local-only folders (`bin/`, `obj/`, `data/`, `site/`) are listed at the end.

## The tree

```text
parasite-client-bedrock/
├── ParasiteClient.slnx              Visual Studio solution: client, launcher, gate tests (x64, Debug/Release)
├── build.ps1                        Builds everything with MSBuild, then runs the gate tests
├── mkdocs.yml                       This documentation site: theme, nav, Markdown extensions
├── README.md                        Project overview
├── LICENSE                          GPL-3.0 for the code
├── ASSETS-LICENSE.md                The ParasiteGames art is all rights reserved, not GPL
├── THIRD-PARTY.md                   Vendored libraries and their licences
├── props/
│   └── Common.props                 Shared C++ settings: output folders, C++ latest, /W4, static CRT
├── client/                          ParasiteClient.dll, loaded into the game
│   ├── ParasiteClient.vcxproj       Picks up src\**\*.cpp automatically, toolset v145
│   ├── res/
│   │   ├── overlay.rc               Embeds the emblem, smoke and vein PNGs as RCDATA
│   │   └── *.png                    The art itself (all rights reserved)
│   └── src/
│       ├── dllmain.cpp              DllMain, start-up order, unload sequence
│       ├── Version.hpp              PC_VERSION and PC_TESTED_GAME_VERSION
│       ├── pch.hpp                  Precompiled header (Windows, D3D, std, imgui.h)
│       ├── core/                    Plumbing: hooks, log, config, paths, game info, options.txt, local profiles
│       │   ├── Hooks.cpp            MinHook wrapper: named hooks, removed together on unload
│       │   ├── Config.cpp           data\config.json, saved a second after a change
│       │   └── Paths.cpp            Finds the data folder from where the DLL was loaded
│       ├── gate/                    The mode gate
│       │   ├── GateLogic.hpp        Pure logic: signals, evaluate(), scopes, the 1.5 s stabiliser (unit-tested)
│       │   ├── ServerRulesLogic.hpp Pure logic for server-rules features (unit-tested)
│       │   └── ModeGate.cpp         Collects the signals: open world files, ticks, server joins
│       ├── rules/                   The server-rules list (data\server-rules.json) and the current server
│       ├── sdk/                     Everything that reads or calls the game
│       │   ├── Signatures.cpp       kBuiltIn pattern table and the libhat scanner
│       │   ├── GameData.cpp         Tick hooks, your player, PlayerTick, status for Diagnostics
│       │   ├── Entt.cpp             Read-only access to the game's EnTT registry
│       │   ├── World.cpp            Entities, camera and projection, reach and instant-break hooks
│       │   ├── Camera.cpp           FOV, perspective, freelook, bob, time, weather, fog hooks
│       │   ├── Chat.cpp             Reading and sending chat and commands, death info, nick
│       │   ├── GameUi.cpp           Chat history, scoreboard, vanilla HUD controls, inventory screens
│       │   ├── Gameplay.cpp         Inventory, placing, eating, knockback, status flags, player list
│       │   ├── Render.cpp           Freecam camera, outline, hurt colour, hand, particles, render passes
│       │   └── ...                  Abilities, Blocks, Combat, Effects, Options, Stats
│       ├── modules/                 Features
│       │   ├── Module.hpp           The Module base class: settings, scope, callbacks, HUD helpers
│       │   ├── ModuleManager.cpp    Enforces the gate every frame, key binds, calls the callbacks
│       │   ├── Registry.cpp         Creates every feature, in menu order
│       │   ├── HudText.hpp          labelValue, glide, text and other HUD drawing helpers
│       │   ├── FeatureLogic.hpp     Pure logic: decisions some features make (unit-tested)
│       │   ├── qol/                 Safe features (HUD, visuals, input, chat, extras), one group per file
│       │   └── op/                  Overpowered features (movement, vision, world, combat)
│       ├── render/                  Overlay on the game's swapchain
│       │   ├── Overlay.cpp          Present / ResizeBuffers hooks, ImGui on D3D12 or D3D11
│       │   ├── PostFx.cpp           Screen effects and the frosted blur (D3D11)
│       │   ├── Draw3D.cpp           Lines, boxes and labels in the world
│       │   └── Screenshot.cpp       Back buffer to PNG on a worker thread
│       ├── ui/                      Everything drawn with ImGui besides the features' own HUD items
│       │   ├── Ui.cpp               The per-frame order: pipe, features, HUD, editor, menu, splash
│       │   ├── Theme.cpp            Colours, fonts, style, the "ui" config section
│       │   ├── HudKit.cpp           Panels, glow, key cells, meters, gliding numbers, toasts
│       │   ├── Art.cpp              Decodes the embedded PNGs with WIC, registers ImGui textures
│       │   ├── Sound.cpp            Synthesised sound effects through XAudio2
│       │   ├── Menu.cpp             The full in-game menu (Insert)
│       │   ├── HudEditor.cpp        The live HUD editor
│       │   ├── QuickWheel.cpp       The Quick Wheel
│       │   ├── Splash.cpp           The loading splash
│       │   └── Diagnostics.cpp      The in-game Diagnostics page
│       ├── input/                   Window subclass, raw input and GameInput blocking, held and hidden keys, CPS
│       ├── net/                     Read-only socket watch: server joins, ping, disconnects, host names
│       ├── ipc/                     IpcServer: the launcher's named pipe
│       └── test/                    GameTest.cpp: the in-game self-test
├── common/                          Pipe protocol and JSON for the client (the launcher mirrors them in C#)
│   ├── Ipc.hpp                      Pipe name, message size limit, launcher window title, command list
│   └── Json.cpp                     Small JSON parser and writer
├── launcher/                        ParasiteLauncher.exe (WPF, .NET Framework 4.7.2)
│   ├── ParasiteLauncher.csproj      Classic MSBuild project, output to ..\bin\<config>\
│   ├── App.cs                       Entry point: --selftest, --gametest, or the window
│   ├── MainWindow.cs                Top bar, tabs, mode pill
│   ├── Theme.xaml                   Palette, fonts and control styles
│   ├── Core/                        No UI: game, injection, pipe, state, settings, tests
│   │   ├── Worker.cs                Background loop: find the game, inject, unload, reload
│   │   ├── Injector.cs              Copies the DLL to data\runtime, LoadLibraryW injection, unload event
│   │   ├── ClientLink.cs            Pipe client: polls the state, sends commands
│   │   ├── ClientState.cs           The state JSON, typed
│   │   ├── Profiles.cs              data\profiles: save, apply (as pipe commands), delete
│   │   ├── GameKeys.cs              The game's own key bindings from options.txt, for clash checks
│   │   ├── Updater.cs               One-click updates from GitHub Releases; Authenticode checks
│   │   ├── SelfTest.cs              --selftest: the launcher against made-up client states
│   │   ├── GameTestCli.cs           --gametest: runs the in-game self-test and waits for the report
│   │   └── CrashCatcher.cs          Saves a crash dump if the game crashes during --gametest
│   ├── UI/                          Pages (Home, Features, Tools, Settings), feature cards, backdrop
│   ├── Assets/                      Emblem, smoke, veins, icon (all rights reserved)
│   └── Fonts/                       Oswald (OFL) and Special Elite (Apache 2.0) with their licences
├── tests/
│   ├── GateTests.vcxproj            Console app, includes client\src for the gate headers
│   └── src/GateTests.cpp            Checks of GateLogic.hpp, ServerRulesLogic.hpp and FeatureLogic.hpp
├── third_party/                     Vendored, each with its licence
│   ├── imgui/                       Dear ImGui 1.93.1 with the DX11 and DX12 backends
│   ├── minhook/                     MinHook
│   └── libhat/                      libhat signature scanner
├── tools/
│   ├── re/                          Reverse-engineering toolkit for new game versions
│   │   ├── README.md                How to use the scripts
│   │   ├── sigcheck.py              Checks a sigs-*.json file against a game exe
│   │   ├── sigmaker.py              Makes the shortest unique pattern for an address
│   │   ├── anchors.py               Finds functions by the strings the game keeps
│   │   ├── xrefs.py                 Who references a string, an address, or calls a function
│   │   ├── disasm.py                Disassembles a function (capstone)
│   │   ├── pe.py                    PE64 reader used by the others
│   │   ├── entt_hash.py             EnTT component type ids
│   │   ├── compsize.py              EnTT component sizes from the code
│   │   ├── crashstack.py            Reads a --gametest crash dump
│   │   ├── sigs-<version>*.json     Signatures for one game version, one file per area
│   │   ├── FINDINGS*.md             What's known about the game's code, with confidence levels
│   │   └── entt_names-1.26.70.txt   Every EnTT type name in 1.26.70.3
│   ├── bds/
│   │   └── start-test-server.ps1    Local Bedrock Dedicated Server for SERVER-mode testing
│   ├── release/
│   │   ├── make_release.ps1         Builds, signs and publishes a release (see Releasing)
│   │   └── make_installer_art.py    The installer's wizard pictures from the launcher art
│   └── docs/
│       ├── gen_features.py          Generates docs/using/features.md from client/src/modules
│       └── make_banner.py           Builds the docs banner, emblem and favicon from the launcher art
├── docs/                            This site (MkDocs Material)
│   ├── requirements.txt             Pinned mkdocs and mkdocs-material
│   ├── assets/                      Banner, emblem, fonts, stylesheet, screenshots
│   ├── getting-started/, using/     User pages (using/features.md is generated: never edit it)
│   ├── dev/                         These developer pages
│   └── reference/                   Files, troubleshooting, FAQ, changelog, licence
└── .github/workflows/docs.yml       Checks the catalogue, builds the site strictly, deploys to GitHub Pages
```

## Not in git

`.gitignore` keeps these out of the repository:

| Folder | What's there |
|---|---|
| `bin/<Debug or Release>/` | Build output: `ParasiteClient.dll`, `ParasiteLauncher.exe`, `GateTests.exe`, their `.pdb` files, and `licenses/`. |
| `obj/` | Intermediate build files, one folder per project and configuration. |
| `data/` | Everything the client and launcher write at run time. See [Files and settings](../reference/files.md). |
| `tools/bds/server/`, `tools/bds/server.log` | The Bedrock Dedicated Server that `start-test-server.ps1` downloads, and its output. |
| `site/` | `mkdocs build` output. |

## Where to start reading

- New to the code: [`client/src/dllmain.cpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/dllmain.cpp), then [`ui/Ui.cpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/ui/Ui.cpp) and [`modules/ModuleManager.cpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/modules/ModuleManager.cpp). [Architecture](architecture.md) walks through them.
- Adding a feature: [`modules/Module.hpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/modules/Module.hpp) and a small file such as [`modules/qol/HudBasics.cpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/modules/qol/HudBasics.cpp). See [Writing a feature](writing-a-feature.md).
- A new Minecraft version: [`sdk/Signatures.cpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/sdk/Signatures.cpp) and [`tools/re/`](https://github.com/howlongtillimgone/parasite-client-bedrock/tree/main/tools/re). See [Signatures and game updates](signatures.md).
