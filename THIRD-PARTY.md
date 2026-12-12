# Third-party code

Parasite Client builds on these libraries. They're vendored in `third_party/`, each with its own licence file, and
all are compatible with the GPL-3.0 that covers this project.

| Library | Version | Used for | Licence |
|---|---|---|---|
| [Dear ImGui](https://github.com/ocornut/imgui) | 1.93.1 | The in-game overlay: HUD, menu, wheel, editor (DirectX 11 and 12 backends) | MIT, `third_party/imgui/LICENSE.txt` |
| [MinHook](https://github.com/TsudaKageyu/minhook) | 1.3.4 | Function hooks in the game | BSD 2-Clause, `third_party/minhook/LICENSE.txt` |
| [libhat](https://github.com/BasedInc/libhat) | (vendored) | Fast byte-signature scanning | MIT, `third_party/libhat/LICENSE` |

Tools used to build the docs site (not shipped): [MkDocs](https://www.mkdocs.org/) and
[Material for MkDocs](https://squidfunk.github.io/mkdocs-material/), both MIT.

## Not used

No code from other clients is included. Flarial (AGPL-3.0) was read for ideas only; nothing was copied.
