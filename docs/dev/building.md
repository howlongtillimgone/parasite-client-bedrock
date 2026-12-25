# Building

How to build the client DLL, the launcher and the gate tests from source, and how to build this documentation site. Everything builds on Windows with Visual Studio; the docs build anywhere Python runs.

## Prerequisites

| You need | Why |
|---|---|
| Windows 10 or 11, 64-bit | Every project is x64 only. |
| **Visual Studio 2026** (Community is fine) | The C++ projects pin the **v145** platform toolset, which ships with Visual Studio 2026. `build.ps1` uses its MSBuild. |
| Workload **Desktop development with C++** | MSVC v145 and a Windows 10/11 SDK. The projects ask for `WindowsTargetPlatformVersion` 10.0, which means the newest Windows SDK installed. |
| Workload **.NET desktop development** | The launcher is WPF on **.NET Framework 4.7.2** (`<TargetFrameworkVersion>v4.7.2</TargetFrameworkVersion>`). The runtime is part of Windows 10 and 11; make sure the 4.7.2 targeting pack is ticked in the Visual Studio Installer. |
| Python 3 (optional) | Only for the docs site and the scripts in `tools/`. |
| Minecraft for Windows (GDK) | To run what you built. The signatures in the source are for 1.26.71.1. |

!!! note "No .NET SDK version to match"
    The launcher is a classic (non-SDK-style) .NET Framework project, built by Visual Studio's MSBuild together with the C++ projects. There is no `global.json` and no separate .NET SDK to install.

## Build with `build.ps1`

From PowerShell in the repository root:

=== "Release"

    ```powershell
    .\build.ps1
    ```

=== "Debug"

    ```powershell
    .\build.ps1 -Debug
    ```

The script ([`build.ps1`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/build.ps1)) is short:

```powershell title="build.ps1"
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$msbuild = & $vswhere -latest -products * -requires Microsoft.Component.MSBuild -find 'MSBuild\**\Bin\MSBuild.exe' | Select-Object -First 1
if (-not $msbuild) { throw 'MSBuild not found. Install Visual Studio 2026 with "Desktop development with C++".' }

& $msbuild "$root\ParasiteClient.slnx" -p:Configuration=$config -p:Platform=x64 -m -nologo -v:minimal
if ($LASTEXITCODE -ne 0) { throw "Build failed ($LASTEXITCODE)" }

& "$root\bin\$config\GateTests.exe"
if ($LASTEXITCODE -ne 0) { throw 'Gate tests failed' }
```

1. It finds the newest Visual Studio's `MSBuild.exe` with `vswhere`.
2. It builds the whole solution, [`ParasiteClient.slnx`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/ParasiteClient.slnx), for x64 in parallel (`-m`): the client, the launcher and the gate tests.
3. It runs `GateTests.exe`. A failing gate test fails the build, on purpose: see [Testing](testing.md).

`-Debug` builds Debug instead of Release. `-Rebuild` builds everything from scratch instead of only what changed;
the [release script](releasing.md) uses it.

Release builds put only the PDB's file name into `ParasiteClient.dll` and `ParasiteLauncher.exe`
(`/PDBALTPATH:%_PDB%` for the client, `PathMap` for the launcher), not the folder they were built in.

### Where the output goes

| Path | What |
|---|---|
| `bin\<Release or Debug>\ParasiteClient.dll` (+ `.pdb`) | The client. |
| `bin\<Release or Debug>\ParasiteLauncher.exe` (+ `.pdb`) | The launcher. |
| `bin\<Release or Debug>\GateTests.exe` (+ `.pdb`) | The gate tests. |
| `bin\<Release or Debug>\licenses\` | The launcher fonts' licence files. |
| `obj\<project>\<configuration>\` | Intermediate files. |

Output folders are set once for every C++ project in [`props/Common.props`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/props/Common.props), and in the launcher's `.csproj` for the launcher. `bin/`, `obj/` and `data/` are git-ignored.

### Running what you built

Start `bin\Release\ParasiteLauncher.exe` (or the Debug one). The launcher looks up to five folders above itself for `ParasiteClient.slnx`, so a build inside the repository uses the repository's own `data\` folder for settings, logs and the injected copy of the DLL.

The game never loads `bin\...\ParasiteClient.dll` directly: the launcher copies it to `data\runtime\ParasiteClient-<time>.dll` first. So the usual loop is:

1. Change code.
2. `.\build.ps1` (or build in Visual Studio) while the game keeps running.
3. Click **Reload client** in the launcher. The old copy unloads and the new build is injected, without restarting Minecraft.

## Build in Visual Studio

Open `ParasiteClient.slnx` in Visual Studio 2026, pick **Debug** or **Release** and **x64**, and build the solution. The three projects are:

| Project | Type | Notes |
|---|---|---|
| `client/ParasiteClient.vcxproj` | C++ DLL | Compiles every `src\**\*.cpp` (a new file is picked up without editing the project), `common\*.cpp`, and the vendored ImGui, MinHook and libhat sources. Precompiled header `pch.hpp`. |
| `launcher/ParasiteLauncher.csproj` | C# WPF app | Compiles `Core\*.cs` and `UI\*.cs`. |
| `tests/GateTests.vcxproj` | C++ console app | Includes `client\src` for the gate headers; no game code. |

Visual Studio doesn't run the gate tests for you after a build; run `bin\<config>\GateTests.exe` or use `build.ps1`.

To debug the client, run the launcher, inject, then use **Debug → Attach to Process** on `Minecraft.Windows.exe`. The copy in `data\runtime` was built with a PDB in `bin\`, so Visual Studio can find the symbols.

## Debug and Release

Both configurations come from `props/Common.props` (C++) and the launcher's `.csproj`:

| | Debug | Release |
|---|---|---|
| Optimisation | Off | `MaxSpeed`, intrinsics, function-level linking, COMDAT folding, unused code removed |
| C runtime | Static debug (`/MTd`) | Static (`/MT`) |
| Defines | `_DEBUG` | `NDEBUG` |
| Debug info | PDB | PDB |

Both use the latest C++ language standard, warning level 4, conformance mode, `/utf-8`, `/Zc:__cplusplus` and `/Zc:preprocessor`. The C runtime is linked statically, so the DLL doesn't need a Visual C++ redistributable inside the game. Use Debug when you want to step through code.

## Why there's no CI build of the C++

GitHub's hosted Windows runners don't have the v145 toolset these projects use, so the repository has no workflow that builds the client, the launcher or the gate tests. The only workflow, [`.github/workflows/docs.yml`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/.github/workflows/docs.yml), builds this site.

That makes local checks your job before a pull request:

- [ ] `.\build.ps1` finishes with the gate tests passing.
- [ ] Changes that touch the game were tried with the in-game self-test (`ParasiteLauncher.exe --gametest`) in your own single-player world. See [Testing](testing.md).
- [ ] If you changed a feature's name, description, settings or key, the feature catalogue is regenerated (below).

## Building the docs

The site uses MkDocs with the Material theme. Versions are pinned in [`docs/requirements.txt`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/docs/requirements.txt).

```bash
pip install -r docs/requirements.txt
python tools/docs/gen_features.py        # regenerate docs/using/features.md from client/src/modules
mkdocs serve                             # live preview at http://127.0.0.1:8000
```

Before you push, build it the way CI does:

```bash
python tools/docs/gen_features.py --check
mkdocs build --strict
```

- `gen_features.py --check` fails when [`docs/using/features.md`](../using/features.md) no longer matches the source. That page is generated: never edit it by hand, run the script.
- `--strict` turns warnings into errors, so a broken link or a missing anchor fails the build.

The workflow runs both on every pull request that touches `docs/`, `mkdocs.yml`, `client/src/modules/` or `tools/docs/`, and deploys the site to GitHub Pages from `main`.

[`tools/docs/make_banner.py`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/tools/docs/make_banner.py) rebuilds the banner, emblem and favicon in `docs/assets` from the launcher's art. It needs Pillow, and you only need it when the art changes.

To make an installer and publish a release, see [Releasing](releasing.md).
