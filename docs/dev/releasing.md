# Releasing

A release is a GitHub release on the repository with four files. The launcher's updater reads them, and the docs
site's **Download** button points at them.

| File | What it is |
|---|---|
| `ParasiteClient-Setup.exe` | The installer (Inno Setup 7). The name has no version in it, so `releases/latest/download/ParasiteClient-Setup.exe` is always the newest one. |
| `latest.json` | What the launcher's updater reads: version, installer link, size, SHA-256, the Minecraft version it was tested with, and whether it's signed. |
| `ParasiteClient-x.y.z-symbols.zip` | The PDBs, for reading crash dumps with `tools/re/crashstack.py`. |
| `SHA256SUMS.txt` | Checksums of the other three. |

Everything is made by [`tools/release/make_release.ps1`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/tools/release/make_release.ps1).
It needs Visual Studio 2026 (as for [Building](building.md)), [Inno Setup 7](https://jrsoftware.org/isinfo.php), the
GitHub CLI (`gh`, signed in) for publishing, and Python with Pillow only if the installer's pictures are missing.

## Cutting a release

1. **Set the version** in two places, and keep them the same:
    - [`client/src/Version.hpp`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/client/src/Version.hpp):
      `PC_VERSION` and `PC_VERSION_MAJOR` / `_MINOR` / `_PATCH`;
    - [`launcher/Properties/AssemblyInfo.cs`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/launcher/Properties/AssemblyInfo.cs):
      `AssemblyVersion` and `AssemblyFileVersion` (`x.y.z.0`).
2. **Write the changelog**: a `## x.y.z: ...` section at the top of `docs/reference/changelog.md`. It becomes the
   release notes (links to docs pages are turned into links to the docs site).
3. **Commit** everything.
4. **Build and check it**, without publishing:

    ```powershell
    .\tools\release\make_release.ps1 -Version 0.3.0
    ```

    It checks the version numbers agree and the changelog has the section, rebuilds Release, runs the gate tests
    and the launcher self-test, signs (if set up), builds the installer, writes everything to `dist\`, and checks
    the files for build paths (see below). Try the installer from there if you like.
5. **Publish**:

    ```powershell
    .\tools\release\make_release.ps1 -Version 0.3.0 -Publish
    ```

    The same steps, then it tags `v0.3.0`, pushes the tag, creates the GitHub release with the four files and the
    notes, and checks that `releases/latest/download/latest.json` now names the new version and that the published
    installer matches its SHA-256. From then on, every open launcher offers the update within 6 hours.

| Switch | What it does |
|---|---|
| `-Publish` | Tag and publish (needs a clean git tree and a version that hasn't been released). |
| `-Unsigned` | Don't sign, even when signing is set up. |
| `-AllowDirty` | Build from uncommitted changes, for local tests only. `-Publish` refuses. |
| `-SkipTests` | Skip the launcher self-test. The gate tests always run. |

!!! warning "A release goes to everyone"
    Every launcher with automatic checks on sees a new release within 6 hours. Test the build first: the
    [in-game self-test](testing.md#in-game-self-test) on the tested Minecraft version at least. A release can't be pulled back
    from launchers that have already installed it, so fix forward with a newer version.

## Build paths

Compilers write the folder they build in into the debug information, and that folder usually holds your Windows
user name (`C:\Users\<you>\...`). So `make_release.ps1`:

1. maps a free drive letter (`Z:` down to `P:`) to the repository with `subst`, points `TEMP` there too, and runs
   itself again from that drive, rebuilding everything (`build.ps1 -Rebuild`). The PDBs then only hold `Z:\...`
   paths. The drive letter is removed when the script ends, even if it fails.
2. Release builds also name only the PDB's file in the DLL and the EXE (see [Building](building.md#build-with-buildps1)).
3. Before it publishes, it searches every file it made (the staged files, both PDBs, the installer, `latest.json`,
   the checksums and the notes) for the repository's real folder, your profile folder, your user name and the
   folders in between, as text and as UTF-16. If any turns up, it stops and publishes nothing.

## Signing

Releases are signed with [Azure Artifact Signing](https://learn.microsoft.com/en-us/azure/artifact-signing/) once
it's set up. With signing, the installer, the uninstaller, the launcher and the client DLL carry the publisher's name,
SmartScreen shows it instead of *Unknown publisher*, and the launcher's updater refuses installers that aren't signed
by the same publisher.

To set it up (once):

1. An Artifact Signing account with a **Public Trust** certificate profile, after the account's identity check has
   completed. Your role on the account needs **Artifact Signing Certificate Profile Signer**.
2. On the PC that makes releases: Microsoft's **Artifact Signing Client Tools** and the **Azure CLI**, then sign in
   once with `az login`.
3. Copy [`installer/signing.example.json`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/installer/signing.example.json)
   to `installer/signing.json` (git-ignored) and fill in the account's endpoint (its region, for example
   `https://eus.codesigning.azure.net` for East US), the account name and the certificate profile name. It holds no
   password or key: signing happens in Azure, for whoever is signed in with the Signer role.

`make_release.ps1` then signs everything it builds and checks the signatures before it publishes. Without
`signing.json` it builds an unsigned release and says so.

## The installer

[`installer/ParasiteClient.iss`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/installer/ParasiteClient.iss):

- installs for the current Windows account only, into `%LOCALAPPDATA%\Programs\Parasite Client`, with no admin
  rights (so updates install without a UAC prompt);
- never touches `data\`, and asks before removing it on uninstall (`/REMOVEDATA` removes it in a silent uninstall);
- waits a few seconds for a closing launcher, and takes `/RELAUNCH` to start the launcher again after a silent install
  (the updater runs it with `/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /RELAUNCH /DIR="<launcher folder>"`);
- uses the dark wizard with pictures from
  [`tools/release/make_installer_art.py`](https://github.com/howlongtillimgone/parasite-client-bedrock/blob/main/tools/release/make_installer_art.py)
  (the ParasiteGames emblem, smoke and veins: all rights reserved, see the licence page).

## Testing updates locally

The launcher's updater has switches for testing against a feed on your own PC. They only work with an address on
this PC (`127.0.0.1` or `localhost`):

| Switch | What it does |
|---|---|
| `--update-feed http://127.0.0.1:<port>/latest.json` | Read `latest.json` from there instead of GitHub. Its installer link must be on this PC too. |
| `--update-now` | Press **Update now** as soon as an update is found. |
| `--update-ignore-source` | Offer updates even in a copy built from source. |

For example: install a release into a test folder, serve a folder holding a `latest.json` with a higher version and
the installer with `python -m http.server 8791 --bind 127.0.0.1`, then start the installed launcher with
`--update-feed http://127.0.0.1:8791/latest.json --update-now`. It downloads, checks, installs and opens again; its
`data\logs\launcher.log` and `data\logs\update-install.log` say what happened. The launcher self-test covers the same
checks without a network (see [Testing](testing.md)).
