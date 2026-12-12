# FINDINGS-5: freecam (where the drawn camera position comes from), Minecraft.Windows.exe 1.26.70.3 (static only)

Follows FINDINGS-4 §1, which this corrects. All 42 entries in `sigs-1.26.70-freecam.json` pass `sigcheck.py` (28 functions, 14 instructions; instruction patterns start at the named instruction). Key addresses re-checked by hand 2026-12-11 (`0x5D49800` prologue, read at `0x5D49C5F`/store `0x5D49C69`, lookup `0x5D498A2..0x5D498AE`, callers `0xE613A6` and `0xE64136`).
Confidence: high = seen directly in code, medium = consistent evidence, low = guess. LRP = LevelRendererPlayer (`LevelRenderer+0x488`).

## 0. Why the old hook moved LRP+0x72C but not the picture (high)

The picture's camera position is not read at `0xE61901`. It comes from **`0x5D49800`** (named `LevelRendererPlayer::setupRenderCamera` here, name guessed).
- It doesn't call `getActiveCameraComponent`; it looks the camera up itself (`0x17351C0`).
- Both lookups resolve the context variable `MinecraftCamera::RenderCameraComponent` (`0x119E772B`) → entity → `MinecraftCamera::CameraComponent` (`0x4F6047C7`), through `0x1734AB0` / `0x17351C0`.

It runs twice per frame:

| Call site | Function | Order |
|---|---|---|
| `0xE613A6` (ret `0xE613AB`) | `InGamePlayScreen::_renderLevelPrep` `0xE61200` | **before** the old hook point `0xE61901` |
| `0xE64136` (ret `0xE6413B`) | `InGamePlayScreen::render` `0xE63ED0` | right before `_renderLevel` `0xE642E0` draws the world |
| `0xE63145C` | editor overlay `0xE6306E0` | editor only |

By the render-time call `cam+0x48` held the vanilla value again: either the camera tick (`ClientLevel::cameraTick` `0x3EDE1A0`) ran in between, or render ran before the next prep (medium). The fix is the same in both cases.

## 1. What `0x5D49800` writes (high)

Signature: `void (LRP* rcx, mce::Camera* rdx = *(ScreenContext+0x18), float a xmm2)`. `rcx+0x1168` = `IClientInstance*`.

| Written | From | Used by |
|---|---|---|
| mce::Camera view-stack top | quat `cam+0x38` × `cam+0x64`, rotation only | every pass (camera-relative rendering) |
| mce::Camera projection top (stack `+0x80`) | `cam+0x54` aspect, `+0x58` fov, `+0x5C/+0x60` near/far | all |
| **LRP+0x654..0x65C** | `cam+0x48..0x50` (read `0x5D49C5F`, store `0x5D49C69`) | terrain: chunk origin − LRP+0x654 (`0x5D02AEE`); render params; LRC::preRenderUpdate |
| **LRP+0x660..0x668** | LRP+0x654 + (0, `CameraLiquidOffsetComponent`, 0) (`0x5D49D72`) | entity/outline camera position (`0x5D0371C`, outline `0x5D30E23`) |
| **LRP+0x1024..0x102C** | −(LRP+0x660) (`0x5D4A0AA`, `0x5D4A0BC`) | LevelRenderer::preRenderUpdate `0x5CE2F53`; prep frame data `0xE61554` |
| LRP+0xF18 / +0xF58 | copies of view / projection | prep frame data `0xE61446` |
| LRP+0x11E8..0x11FF | vector from the quaternion | not mapped |
| LRP+0x1020 | `cam+0x54` | — |

- `LevelRendererCamera::render` `0x5CFFC70` copies LRP+0x654 → `*(BaseActorRenderContext+0xA8)+0x2C` and LRP+0x660 → `+0x20` at `0x5D0371C`.
- The sky is camera-centred and needs no position.
- Other writers of +0x654/+0x660 (`0x5D344F0` generic setter, `0x5D50320` shadow camera) are not on the player's per-frame path (medium).

## 2. Readers of the camera position

| Read | Function | When | Does |
|---|---|---|---|
| `0x5D49C5F` (via `0x17351C0` at `0x5D498AE`) | setupRenderCamera `0x5D49800` | prep and render | **the drawn position** (high) |
| getActive `0xE61901` | `_renderLevelPrep` | prep, after the above | → `LevelRenderer::preRenderUpdate` `0x5CE21D0` → **LRP+0x72C** (culling origin only) |
| getActive `0x5CFEDDD` | `LevelRendererCamera::preRenderUpdate` `0x5CFE730` | prep | bakes translate(−cam+0x48) into its matrix copy (LRC+0x740) |
| getActive `0x5D044E2` | `LevelRendererCamera::render` | render | FOV `+0x58` only |
| getActive `0x5D09DDE` | `LevelRendererCamera::render` | render | size helper `0x173C580` (medium) |
| getActive `0xE675FD` | `0xE66ED0` | render | "Fullscreen Effect Mesh" (medium) |
| `0x1734AB0` at `0x3EDC7D1` | `0x3EDC750` (ClientLevel slot 397) | client update | **gameplay**: `cam+0x48` x/z >> 4 → client chunk-source centre (medium) |
| `0x17351C0` at `0x5CE9B42` | `LevelRenderer::takePicture` `0x5CE99E0` | camera item | not per frame |
| others (`0x5DA2692`, `0x5DB4289`, `0xF165BB7`, `0xE55A062`, `0xE62BDBA`) | editor / unidentified | — | — |

- Writers of `cam+0x48` run in the camera ECS, ticked by `ClientLevel::cameraTick` `0x3EDE1A0` (from the client update `0x794DA6C`). Walk bob `0x12C6390` writes it directly (`0x12C66A7`, high).
- Vanilla `/camera … minecraft:free pos` writes the free camera entity's `CameraComponent+0x48`. That entity becomes the RenderCameraComponent, which `0x5D49800` picks up (medium).

## 3. The override

**Recommended (high): pre-hook `0x5D49800`.**
- `cam = getActiveCameraComponent(*(void**)(lrp+0x1168))` (`0x1735410`). If non-null, write the free-camera Vec3 to `cam+0x48..+0x50`, then call the original.
- This covers both per-frame calls. In prep, `0xE61901` (culling) and `0x5CFEDDD` (LRC copy) run later in the same chain and see the same value. The old return-address hook becomes redundant.
- Thread: the client/main thread, the same as the camera ECS (medium).
- The player entity doesn't move. The camera systems recompute `cam+0x48` on their next tick.
- First person doesn't draw your body (force third person to see it), and the hand still draws (dev option `0x11B` or skip `0x5CB4260`). WASD must be swallowed by the client.

**Scoped variant** (if gameplay starts following the free camera, e.g. HitResult or the chunk centre `0x3EDC750`):
1. Save `cam+0x48` in pre-hooks of `0xE61200` and `0xE63ED0`.
2. Write the free-camera position.
3. Restore the saved value in their post-hooks.

**No-component variant:** post-hook `0x5D49800` and set:
- `LRP+0x654 = P`
- `LRP+0x660 = P + d`
- `LRP+0x1024 = −(P + d)`

This also needs the old `0xE61906` write (culling) and `0x5CFEDE2` (LRC copy).

Writing `cam+0x48` at every `getActiveCameraComponent` caller is **not** enough: the read that decides the picture goes through `0x17351C0`, and the prep call runs before those callers.

## 4. Runtime checks

1. Log each `0x5D49800` call (return `0xE613AB` / `0xE6413B`, thread, `cam+0x48`) and each `0x3EDE1A0` call, for the frame order.
2. After the original runs:
   - `LRP+0x654 == cam+0x48`
   - `LRP+0x660 − LRP+0x654` is (0,0,0) out of water
   - `LRP+0x1024 == −LRP+0x660`
3. With the pre-hook on:
   - the picture moves;
   - `LRP+0x72C == P`;
   - HitResult and the block outline stay with the player.
4. Fly about 60 blocks out and look back: no missing chunk sections (chunks beyond what the server sent stay empty).

## Not determined

- The exact frame order.
- Whether HitResult ever reads the camera position.
- The `0x1734C10` object layout.
- What `LRP+0x11E8` holds.
- The third-person orbit fields.
