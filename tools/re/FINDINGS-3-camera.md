# FINDINGS-3: camera and world look, Minecraft.Windows.exe 1.26.70.3 (static only)

For FOV/zoom, freelook/snaplook, no hurt cam / no view bob, time and weather changers, fog colour, block outline and "what am I looking at".
All 37 entries in `sigs-1.26.70-camera.json` pass `sigcheck.py` (25 functions, 12 `entt_assure`).
Confidence: high = seen directly in code, medium = consistent evidence, low = guess.

## 0. How the camera works in this build (high)

The camera is an EnTT ECS in its own **camera registry** (not the actor registry). Systems are registered by name in `0x8BEC3D0`; each system object's vtable slot 5 is its tick. The ones that matter here:

| System (string) | Tick | Per-camera work |
|---|---|---|
| CameraInjectInputLookDeltaSystem | `0x17610E0` | mouse/stick delta from the client camera interface (`vtbl+0x30`, Vec2), scaled, sent as an event (type id `0x1615AE60`) to the cameras |
| CameraOptionBasedActivationSystem | `0x130B2F0` | activates the camera whose `CameraPerspectiveOptionComponent` == current perspective |
| CameraDirectLookSystem | `0xF1C02D0` | lambda `0xF1B5700`: yaw/pitch -> `CameraComponent` quaternion |
| CameraBobSystem | `0x13031F0` | lambdas `0x12C5F90` (hurt/death roll) and `0x12C6390` (walk bob) |
| SetCameraFov | `0xF1C2A40` | lambda `0xF1B58F0`: FOV -> `CameraComponent+0x58` |
| TickUpdatePlayerFromCamera | `0x1317350` | `0x12C8CA0`: camera orientation -> **player** rotation |
| TickCameraShakeApplyToCamera | `0xF1E01F0` | server camera shake |

`MinecraftCamera::CameraComponent` (`0x4F6047C7`, 0x128 bytes): +0x00 HashedString id, **+0x38 orientation quat**, **+0x48 position**, +0x54 aspect, **+0x58 FOV in radians**, +0x5C near, +0x60 far, +0x64 / +0xA4 / +0xE4 mat4 (post-view, saved projection, saved model-view). Evidence: `tanf(cam[+0x58]*0.5)` in `0x173CBA0`, `0x5D49800`, `0x12C6A50`; the bob lambdas write +0x38/+0x48; `0x173CBA0` writes +0xF4..+0x114.

Two API objects reach the systems through registry context variables:
- **VanillaCameraAPI**, vtable `0x103270F0` (ctx `VanillaCameraAPIComponent`, type hash `0xBD843710`): slot 1 `0x12C4F20` hurt-bob params, slot 2 `0x12C5240` walk-bob params, slot 6 `0x12C5C50` perspective. `*(api+8)` = ClientInstance.
- **Camera client API**, vtable `0x10327060`: slot 6 `0x12C43B0` FOV (radians), slot 5 `0x12C4570` camera-shake params (gated by bool option `0x239`, low).

ClientInstance virtuals used along the way (medium): `+0x68` LocalPlayer, `+0x4A8` Options*, `+0x4B0` a float/bool option reader (`vtbl+0x10(id)` = float, `vtbl+0x08(id)` = bool), `+0x508` LevelRenderer (`LevelRenderer+0x488` = LevelRendererPlayer).

## 1. FOV (high)

Flow: option `gfx_field_of_view` (id 0x2F) -> `LevelRendererPlayer::getFov` -> camera client API slot 6 (deg -> rad) -> SetCameraFov lambda -> `CameraComponent+0x58` -> projection.

**`LevelRendererPlayer::getFov` `0x5C941C0`**: `float getFov(LevelRendererPlayer* this /*rcx*/, float a /*xmm1*/, bool applyEffects /*r8b*/)`, degrees.
- `applyEffects = 1`: `clamp(option 0x2F, min, max) * lerp(a, [this+0xF14], [this+0xF10])` (FOV modifier prev/current: sprint, speed, bow).
- `applyEffects = 0`: starts from 70.0 (hand / item projections, callers `0x5C96516`, `0xE68D8D`).
- Then, if `Options::getFieldOfViewToggle()` (`0x2A68BC0`, Options slot 132, option 0x1B2): underwater `[this+0x970] != 0` -> `*60/70`; dead local player -> death zoom (`500/(deathTime+a+500)`).
- Clamp to 5..130; with `applyEffects` also `*= min(1, v.y/v.x)` where `v` comes from `ClientInstance vtbl+0x550` (usually 1).
- `this+0x1168` = ClientInstance*, `this+0x1188` = provider whose `[+0x408]->vtbl[0xD8/8](&out, 0x2F)` returns the FOV option.
- `this` is the same LevelRendererPlayer as in `preRenderUpdate` (both use +0x1188; +0x72C is the camera origin).

**Camera client API slot 6 `0x12C43B0`**: `optional<float>* (api* rcx, optional<float>* out rdx)`. With `GameplayAffectsFovComponent` on the active camera (check `0x173D480`): `getFov(lrp, a, true) * 0.0174533`. Without it, the clamped option value is used directly and `getFov` is not called. Result: float at out+0, has_value at out+4. `lrp = *(ci->vtbl[0x508/8]() + 0x488)`, `ci = *(api+8)`.

**SetCameraFov lambda `0xF1B58F0`**: `(CameraComponent* cam, api* rdx)`; if has_value, `cam+0x58 = value`. The same tick (`0xF1C2A40`) then runs the server custom-FOV ease (`/camera ... fov_set`, `CameraCustomFovComponent`, lambda `0xF1B5970`), which overrides it.

Recommended hook for Zoom / FOV changer: **`getFov`**. Call the original and return your value only when `applyEffects` (r8b) is 1. Leave `applyEffects == 0` alone (that is the hand). Return degrees. Fallbacks: post-hook `0x12C43B0` (radians, also covers cameras without GameplayAffectsFov), or post-hook `SetCameraFov::tick 0xF1C2A40` and write `cam+0x58` (also beats server custom FOV). The `CameraComponent*` comes from the lambda's rcx.

**Base FOV** (the user's setting): `opts = ci->vtbl[0x4A8/8](ci)`; `opts->vtbl[1](opts, &opt, 0x2F)`; follow `while (o2 = *(*(opt+8)+0x238)) opt = o2;` then FloatOption `+0x10 min, +0x14 max, +0x18 value` (30..110). Every Options getter here (`0x2A68420`, `0x2A68BC0`, `0x2A66C40`) uses this pattern. This replaces the failed heap scan from FINDINGS-2. Read it; don't write it (it is saved to options.txt).

Runtime checks: the getFov hook fires every frame with r8b=1 from `0x12C4435`; the return is about 60-110 when walking and rises when sprinting; `*(float*)(cam+0x58)` ~= that * pi/180; forcing 30 zooms the world but not the hand.

## 2. Perspective, freelook and snaplook

**The player's rotation now comes from the camera** (high). Mouse delta -> camera (`CameraDirectLookComponent` in first person, `CameraOrbitComponent` in third) -> `TickUpdatePlayerFromCamera` -> `VanillaCamera::updatePlayerFromCamera` `0x12C8CA0` writes the player's rotation. `LocalPlayer::applyTurnDelta` was not located and isn't needed.

**`updatePlayerFromCamera` `0x12C8CA0`** `(CameraComponent const* cam /*rcx*/, UpdatePlayerFromCameraComponent* /*rdx*/, Actor* localPlayer /*r8*/)`: quaternion `cam+0x38` -> pitch/yaw in degrees (asin/atan2, 57.2958, wrap to [-180,180)), with aim-assist override, boat and body-rotation cases. It writes:
- `ActorHeadRotationComponent` (`0xBABE7211`, 8 bytes)
- `*(Actor+0x258)` = ActorRotationComponent: +0 rot (pitch, yaw), +8 previous rot (re-wrapped). Medium: matches the 16-byte size in FINDINGS.

Its only caller is the TickUpdatePlayerFromCamera views (`0x12C9600` -> jmp, `0x12C9C80`).

**`CameraDirectLook::applyLook` `0xF1B5700`** `(CameraComponent* rcx, CameraDirectLookComponent* rdx)`: `dl+0` yaw (rad) += `dl+8` (pending yaw delta, then zeroed), wrapped with 2pi/-pi; `dl+4` pitch (rad); builds the quaternion into `cam+0x38..+0x44`. `CameraOrbitComponent` (76 bytes) layout is not mapped.

**Perspective** (high): option `game_thirdperson` id **3** (IntOption, value at +0x18 of the effective option).
- `Options::getPlayerViewPerspective` `0x2A68420` (Options vtable `0x103B7310` slot 118, `+0x3B0`) -> int. Values 0 = first person, 1 = third person back, 2 = third person front (medium: matches the option and Flarial's enum).
- The camera reads it through `VanillaCameraAPI::getPlayerViewPerspective` `0x12C5C50` (tail call), from `CameraOptionBasedActivationSystem::tick` `0x130B2F0`. Every tick that activates the camera entity whose `CameraPerspectiveOptionComponent` (int) equals the value.
- Snaplook / temporary third person: hook `0x12C5C50` (camera path) or `0x2A68420` (all readers) and return 1 or 2 while the key is held. Don't write the option (it is saved and the F5 cycle reads it).

**Freelook recipe** (medium; needs a runtime test):
1. Key down: optionally force perspective 1 via the hook above; set a flag.
2. While the flag is set, hook `0x12C8CA0` and return without calling the original. The camera keeps turning with the mouse; the player keeps its rotation, and so do movement and the server.
3. Key up: clear the flag, then put the camera back on the player's yaw/pitch. Otherwise the player snaps to where the camera points. First person: in the `0xF1B5700` hook set `dl[0] = yaw_deg*pi/180`, `dl[4] = pitch_deg*pi/180` from `*(Actor+0x258)` once. Third person: the orbit yaw/pitch fields are unmapped. Test whether switching perspective back (first-person camera untouched while inactive) is enough.

Runtime checks: the `0x12C8CA0` hook fires once per frame/tick with r8 == the local player (`*(r8+0x10)` is the client registry); `*(float*)(*(r8+0x258)+4)` tracks the yaw in degrees; the `0xF1B5700` hook's `dl[0]` matches yaw in radians in first person; returning 2 from `0x12C5C50` shows the front camera next tick.

## 3. Hurt camera and view bobbing (high)

Both run in `CameraBobSystem::tick` `0x13031F0` over cameras with `VanillaCamera::CameraBobComponent`, with the VanillaCameraAPI as r8.

**Hurt / death roll: `0x12C5F90`** `(CameraComponent* rcx, entityRef rdx, VanillaCameraAPI* r8)`. It calls `api slot 1` = `getHurtBobParams` `0x12C4F20`, out = `{+0 deathTime+a (0 if alive), +4 hurtDir rad (Actor+0x3E8 * pi/180), +8 (hurtTime-a)/10 with hurtTime = **(int**)(Actor+0x460), +0xC gfx_damagebobbing (option 0x27, float 0..1), +0x10 has_value}`. Then:
- death: roll `40 - 8000/(deathTime+200)`
- hurt: `sin(p^4*pi) * 14 * damageBob` about Z, rotated by hurtDir

It writes only the orientation `cam+0x38`.
- No hurt cam, simplest: hook `0x12C5F90` and return (also drops the death tilt).
- Keep the death tilt: post-hook `0x12C4F20` and zero `out+8`, or set `out+0xC = 0`.
- Native equivalent: the Damage Bobbing slider (option 0x27) at 0.

**Walk bob: `0x12C6390`** (same args). It uses `api slot 2` = `getWalkBobParams` `0x12C5240`, which returns has_value=0 when `Options::getViewBobbing()` (`0x2A66C40`, slot 60, bool option **0x26** `gfx_viewbobbing`) is false. It writes position `cam+0x48..+0x50` and orientation `cam+0x38`.
- No view bob: hook `0x12C6390` and return, or post-hook `0x12C5240` and clear `out+0x10`.
- Hooking `0x2A66C40` to return 0 is broader (hand bob too).

Runtime checks: taking damage calls `0x12C4F20` with `out+8` going 1 -> 0 over ~10 ticks; with `0x12C5F90` skipped the screen doesn't roll.

## 4. Time of day and weather for rendering

**Time** (high): `Level::getTime()` = Level vtable `+0x428` (int ticks). `Dimension::getTimeOfDay(int time /*edx*/, float a /*xmm2*/)` = Dimension vtable slot 31 (`+0xF8`) -> celestial angle 0..1 (`f = (time%24000 + a)/24000 - 0.25`, wrapped, `f + ((1-(cos(f*pi)+1)/2) - f)/3`).

| Dimension | Vtable (Dimension subobject) | slot 31 |
|---|---|---|
| Overworld (ctor `0x803E450`) | `0x105D6760` | **`0x3D4FDE0`** (leaf, no .pdata) |
| Nether (ctor `0x803EDF0`) | `0x105D64D0` | `0x101BEA0` returns 0.5 |
| The End (ctor `0x803F300`) | `0x105D68D0` | `0x8C5C40` returns 0 |
| data-driven/generic (ctor `0x3D4EF70`) | `0x10453C20` | `0x3D4FCE0` (uses fixed time `+0x538` when byte `+0x53C`==1) |

The sky renderer (`0x5CFFC70`, around `0x5D082C8`) does `dim = *(LRP+0x990); angle = dim->vtbl[0xF8](level->getTime(), a)`. Moon phase there = `(getTime()/24000) & 7`. `Dimension::getSkyDarken`-like `0x3D56290` (name guessed) is called from renderers `0x5D27C00` and `0x5E0C140`.

TimeChanger: hook `0x3D4FDE0` (and `0x3D4FCE0`); when `this == *(LRP+0x990)` return `orig(this, wantedTime, 0)`. In local worlds the server's Overworld runs the same function (sleep, skylight, mobs), so the `this` filter is required for a visual-only change.

**Weather** (high for layout, medium for names): `Weather* = *(Dimension+0x1E8)`, 0x68 bytes, vtable `0x10285090`. From `Weather::tick` `0xC21B90`:

| Offset | Field |
|---|---|
| +0x30 | int tick count |
| +0x34 / +0x38 / +0x3C | oRainLevel / rainLevel / rain target (step 0.01 per tick) |
| +0x40 / +0x44 / +0x48 | oLightningLevel / lightningLevel / lightning target |
| +0x4C | float used by sky darkening (`1 - x*5/16`); not set in tick, meaning unknown |
| +0x50 | int countdown |
| +0x58 | Dimension* |

The renderers read `lerp(a, +0x34, +0x38)` for rain (`0x5CEF6B0`, `0x3EDC930`). Sky darkening uses `lerp(+0x40, +0x44)` for thunder. Server-side tick also copies to LevelData `+0x374` (rain) / `+0x37C` (lightning).

WeatherChanger (visual): post-hook `Weather::tick` and, when `*(w+0x58)` is the client dimension (or the Level says client side: Level `vtbl+0x9E8`), set +0x34/+0x38/+0x40/+0x44 (and +0x4C) to 0, or to 1 for forced rain. Rewriting once per frame from the render hook also works. `[Dimension+0x100] == 1` gates weather.

Runtime checks: in rain `+0x38` ~ 1.0 on the client dimension; a getTimeOfDay hook returning 0.5 gives night sky only on the client (server time and `/time query` unchanged).

## 5. Fog colour and block outline

**Fog colour** (high for the function, medium that it decides the final fog): `getBrightnessDependentFogColor` = Dimension vtable slot 24 (`+0xC0`), `Color& (Dimension* rcx, Color& out rdx, Color const& base r8, float brightness xmm3)`.
- Overworld/generic: `0x3D4FC70` (`rg *= b*0.94+0.06`, `b *= b*0.91+0.09`).
- Nether/End: `0x3D56020` (copy).

Both are leaf functions without .pdata. FogColor: post-hook both and write 4 floats (RGBA) to `*rdx`. Fog in this build is also data-driven (FogDefinition / biome fog settings, volumetric fog), so check at runtime that the change is visible. If not, look for the fog colour use in the renderer around `0x5CFFC70`.

**Block outline**: not found statically.
- LevelRendererPlayer +0x1090 holds the `selection_overlay` material, set in `0x5D1D1D0`.
- The `block_selection_box` material is referenced in `0x4CA4E00`.
- Option `gfx_classic_box_selection` (~id 0x1A1) picks outline vs overlay.

Next step: find the reader of the local HitResult (section 6) inside LevelRendererPlayer rendering, or break on the `selection_overlay` material use at runtime.

## 6. What the player is looking at (medium)

Path (from `ClientInstance::processHitResults` `0x79591A0`):
`player = ci->vtbl[0x68/8]()`; in the **actor** registry (`player+0x10`, entity `player+0x18`) read `HitResultComponent` (`0x5AF5CF0E`, assure `0x35D2EC0`). Its 8-byte payload is `holder*` (vtable `0x1046C780`, 0x20 bytes) with `std::vector` begin/end at **holder+0x08 / +0x10**. Each element is 0x110 bytes = two HitResults of 0x88 bytes (+0x00 and +0x88). Use element 0, HitResult at +0x00 (the code handles element 0 as primary; the second HitResult of the pair is probably the liquid hit).

HitResult (0x88 bytes; copy code in `0x7959330`, type/face reads at `0x795979C`, `0x795998C`):

| Offset | Field |
|---|---|
| +0x00 | Vec3 ray start |
| +0x0C | Vec3 ray dir |
| +0x18 | int type: 0 block, 1 entity, 2 entity out of range, 3 none |
| +0x1C | u8 face (0 down, 1 up, 2 north, 3 south, 4 west, 5 east; medium) |
| +0x20 | BlockPos (3 x int) |
| +0x2C | Vec3 hit position |
| +0x38 | weak entity ref: weak_ptr ptr +0x38, control +0x40, EntityId (u32) +0x48 |
| +0x50 .. +0x84 | liquid-hit and flags (not mapped) |

For an entity hit, use the id at +0x48 with the client registry (FINDINGS pool lookup), or the weak_ptr. Block name: `BlockSource::getBlock(pos)` + the FINDINGS-2 runtime name calibration.

Runtime checks: looking at a block gives type 0, the right face and BlockPos; looking at a mob gives type 1 with +0x48 an entity in the ActorType pool; looking at the sky gives 3. Confirm holder vtable == base+0x1046C780 and `(end-begin) % 0x110 == 0`.

## Runtime checks, in order

1. `sigcheck` patterns match once in memory; the leaf functions `0x3D4FDE0`, `0x3D4FC70`, `0x3D56020` need a hook that copes with no unwind info (plain jmp detour is fine).
2. `getFov` (r8b=1) per frame and `cam+0x58` == result*pi/180.
3. Perspective hook: return 1/2 -> camera switches next tick; restore when released.
4. Freelook: `0x12C8CA0` hook r8 == local player; skipping it leaves `*(Actor+0x258)` constant while the view turns; restore direct-look yaw/pitch on release.
5. Bob/hurt: skipping `0x12C5F90` / `0x12C6390` removes roll / walk bob.
6. Time/weather: `this`/dimension filter equals `*(LRP+0x990)`; server values unchanged in a local world.
7. HitResult: type/face/pos as above.

Wrap every read in SEH; camera lambdas run on the client thread (same as `preRenderUpdate`).
