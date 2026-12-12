# Contributing to Parasite Client

Thanks for helping. Bug reports, fixes, new quality-of-life features, signature updates for new Minecraft versions
and docs improvements are all welcome.

## The one hard rule: fair play

Parasite Client keeps overpowered features off anywhere other players could be affected without agreeing to it.
**Contributions must keep it that way.** These won't be accepted:

- anything that lets an overpowered feature (scope `OpSelf` or `OpSolo`) run on a server, a Realm or someone else's
  world, or a setting, key or debug switch that overrides the mode gate;
- anything that weakens the gate's checks or makes it fail open instead of safe;
- anything meant to hide the client from a server's anti-cheat or to get around a server's rules.

New features that affect other players or the world belong in `client/src/modules/op` with the right scope. When in
doubt, pick the stricter scope and say why in the pull request.

## Before you start

- For anything bigger than a small fix, open an issue first so we can agree on the approach.
- Read the developer docs: [Architecture](https://minecraft.parasitegames.studio/dev/architecture/),
  [Writing a feature](https://minecraft.parasitegames.studio/dev/writing-a-feature/) and
  [Testing](https://minecraft.parasitegames.studio/dev/testing/).

## Building and testing

You need Visual Studio 2026 with the C++ (MSVC v145) and .NET desktop workloads. Then:

```powershell
.\build.ps1
```

That builds everything into `bin\Release` and runs the gate tests; they must all pass. There's no CI build of the C++
code (GitHub's runners don't have the v145 toolset yet), so please build and test locally and say what you ran in
the pull request:

- **Gate tests** (from `build.ps1`): required for every change.
- **Launcher self-test**: `bin\Release\ParasiteLauncher.exe --selftest <folder>` for launcher changes.
- **In-game test**: `bin\Release\ParasiteLauncher.exe --gametest`, in one of your own single-player worlds, for
  client changes. Don't attach `data\selftest` pictures or logs without checking them first: they can show your
  gamertag.

Releases (the installer and the launcher's updates) are made by the maintainer with `tools/release/make_release.ps1`;
see [Releasing](https://minecraft.parasitegames.studio/dev/releasing/). Pull requests don't need to change version
numbers.

## Code style

- Follow the code around you: C++23, four spaces, `camelCase` functions, `m_` members, short comments that say why.
- Keep game offsets and signatures in `client/src/sdk`, never inside features.
- Every game call that writes memory must check that the data it found is valid first, and fail safe if not.
- Overpowered features check the gate again on the game thread before acting (see `OpModule::allowed()`).
- British spelling in user-facing text (colour, favourite), plain short sentences.

## Docs

The docs site lives in `docs/` and is built with MkDocs Material.

```powershell
pip install -r docs/requirements.txt
python tools/docs/gen_features.py    # after adding or changing a feature
mkdocs serve                         # preview at http://127.0.0.1:8000
```

`docs/using/features.md` is generated from the source: edit the feature's name and description in the code, then
re-run the generator. The docs workflow fails if the page is out of date or if `mkdocs build --strict` has any
warnings.

## Pull requests

- One topic per pull request, with a clear description of what and why.
- Say which game version you tested with, and which tests you ran.
- Don't include build output, `data\` files, crash dumps or anything personal.
- By contributing you agree that your contribution is licensed under the GPL-3.0, like the rest of the code. Don't
  contribute art: the project's art is all rights reserved (see `ASSETS-LICENSE.md`).

## Reporting security problems

If you find a way to make the gate fail open (overpowered features running where they shouldn't), please don't post
the details publicly. Open an issue that only says you've found one, and we'll arrange a private way to share it.
