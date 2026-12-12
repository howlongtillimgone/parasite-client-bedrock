# FINDINGS-4: rendering, Minecraft.Windows.exe 1.26.70.3 (static only)

For freecam, block outline, hurt colour, view model and swing, item physics, glint, particles, render toggles, nametags and capes.
All 43 entries in `sigs-1.26.70-render.json` pass `sigcheck.py` (35 functions, 8 instructions; instruction patterns start at the named instruction, offset 0).
Confidence: high = seen directly in code, medium = consistent evidence, low = guess. Everything here runs on the client render thread. Wrap reads in SEH.

## 0. Rendering in this build (high)

- `LevelRendererCamera::render` **`0x5CFFC70`** is the main world pass (LevelRendererPlayer vtable `0x104F32F0` slot 29; also `0x104F2B78`, `0x104F31A8`, `0x104F3668`). Profiler labels "Level renderer camera - Render sky/entities/particles (new|old)/weather/clouds/name tags/cursor...". Most passes end in `FrameBuilder::insert<...Description>`:

| Description | Inserted in | Caller |
|---|---|---|
| RenderSky / Stars / EndSky / CelestialBody | `0x5CF27F0` | `0x5CFFC70` @ `0x5D04F90` |
| RenderWeather | `0x5DF3940` | WeatherRenderer `0x5DF20A0` |
| RenderParticle | `0x3832800` | `0x38653C0` (new), `0x38316D0` (old) |
| RenderBatchActor | `0x32FE790` | `0x32FA290`, `0x5F52510` |
| RenderItemInHand | `0x5CA4A70` | `0x5CA3DD0` |
| RenderNametag | `0x365DE60` | NameTagRender::renderOne `0x365E1E0` |
| RenderBlockSelectionOverlayBlockEntity | `0x5D31A80` | overlay highlight for block entities |

- **ScreenContext:** `+0x18` = MatrixStacks; `+0x30` = pointer to the current shader colour (`float4` + dirty byte at `+0x10`); `+0xB0` = Tessellator (medium). `BaseActorRenderContext`: ScreenContext at `+0x28`, partial tick at `+0xB0` (medium).
- **MatrixStack** (`push` = **`0x4B52DC0`**): `+0x08` deque map, `+0x10` map size (power of 2), `+0x18` offset, `+0x20` size, `+0x38` dirty byte. Top = `map[(off+size-1) & (mapsize-1)]`, a 64-byte column-major mat4 (translation at `+0x30`). MatrixStacks: stack0 `+0x00`, **world stack `+0x40`** (fields `+0x48/+0x50/+0x58/+0x60`, dirty `+0x78`), stack2 `+0x80`.
- **Developer render options** (bool; value byte at `+0x10` of the effective option; registration in `0x37B39A0`): `0x114` disableRenderTerrain, `0x115` Entities, `0x116` unknown, `0x117` Particles, `0x118` Sky, `0x119` Weather, `0x11A` Hud, `0x11B` ItemInHand, `0x1A1` gfx_classic_box_selection ("Outline Selection"). Read as in FINDINGS-3: `provider->vtbl[0xD8/8](&opt, id)`, then follow `while (o2 = *(*(opt+8)+0x238)) opt = o2`, byte at `+0x10`.

## 1. Freecam (high)

```
GameRenderer::renderLevelPrep 0xE61200   ('Render level prep', vtable 0x10310A90, per frame from 0xE60C70)
  0xE61901  cam = getActiveCameraComponent(*(ci**)(this+0x198))   ; 0x1735410
  0xE6190C  movsd xmm0,[rax+0x48] ; movss xmm1,[rax+0x50]          ; cam position
  0xE61C4C  call 0x5CE21D0(rcx=r8 obj, rdx=ScreenContext, r8=&args) ; LRP+0x72C = camera origin
```
- **`getActiveCameraComponent` `0x1735410`** `(IClientInstance*)`: `ci->vtbl[0x468/8]` → camera manager → `0x1734AB0` → active `CameraComponent*` (may be null). All 10 callers are render-side.
- The view matrix is rotation-only (`0x173CBA0`, quaternion at `cam+0x38`, saved to `cam+0xE4`); positions are camera-relative, so moving `cam+0x48` moves origin, culling and sky together.
- Systems that write `cam+0x48` before render: CameraAttach `0x7D1BFA0`, Offset `0xF1D69B0`, SetPosition `0xF1D82A0`, FlyMove `0xF1C4A50`, Blend `0x7D2B1D0`; walk bob `0x12C6390`.

**Recipe:** pre-hook `0xE61200`; `cam = 0x1735410(*(void**)(this+0x198))`; if non-null write your Vec3 to `cam+0x48..+0x50` every frame. Turn the view without turning the player by skipping `updatePlayerFromCamera` (FINDINGS-3 freelook). Force third person to see your body. Not mapped: the movement input handler (the client must swallow WASD itself).

Runtime checks: `cam+0x48` ≈ eye position before the write; `LRP+0x72C` equals it after `0x5CE21D0`; chunks render from the new point; the block outline and HitResult stay with the player.

## 2. Block outline (high)

```
LevelRendererPlayer::renderHitSelect 0x5D34070 (LRP*, BaseActorRenderContext*, BlockSource&, BlockPos const&, bool)
  call site 0xE649E1 once per frame; opt 0x1A1: 1 -> renderClassicOutline 0x5D30B80, 0 -> renderOverlaySelection 0x5D31A80
```
- **Classic outline `0x5D30B80`:** 12 edges from `OutlineEdgeBuilder 0x5D306F0` (lambda: `+0` Tessellator, `+0x10` → camera pos, `+0x18` → float half-width). Width `0.003/max(1,d)` for d ≤ 3 else `0.001`. Colour `(0,0,0,1)` written to `*(SC+0x30)` at `0x5D31929`. Material `LRP+0x10F0` "selection_box". Draw **`renderMeshImmediately 0x5DF4B80`**.
- **Overlay `0x5D31A80`:** colour `(0.65,0.65,0.65,1)` (or white) to `*(SC+0x30)`; materials `LRP+0x1090/+0x10A0/+0x10B0`; draw **`renderMeshImmediately 0x5DF51D0`**.
- **Recolour:** hook `0x5D34070` (set a thread-local flag around the original); hook both renderMeshImmediately `(ScreenContext* rcx, Tessellator* rdx, MaterialPtr const* r8, ...)`: while the flag is set write RGBA to `*(float4*)(*(void**)(rcx+0x30))` and byte `+0x10` = 1.
- **Thickness (classic only):** pre-hook `0x5D306F0`, write an absolute width to `**(float**)(rcx+0x18)` (runs 12 times with the same pointer).

## 3. Hurt colour (medium)

- Default hurt tint `(1,0,0,0.25)` at `.rdata 0x10312A20`.
- Batched path `ActorRenderDispatcher::renderBatched 0x5F52510`: `0x5F569E7` reads `hurtTime = **(int**)(actor+0x460)`; **`0x5F5D872`** `movaps xmm6,[0x10312A20]`; **`0x5F5DB68`** `movups [rdx],xmm6` writes it into the mob's overlay colour slot when `cl&1`.
- Recolour: detour at `0x5F5D872`/`0x5F5DB68`, or point the disp32 at your own 16-byte buffer within ±2 GB. Don't patch `.rdata 0x10312A20` (also used by item rendering `0x7790D50` and `0xF0CCD0`).
- Not found: the legacy non-batched path (paper dolls), the shader overlay uniform write.

## 4. View model and swing (high)

- First-person pass `0xE68BC0` → **`ItemInHandRenderer::render` `0x5CB4260`** `(this, ctx, Player*, 0x21)`: pushes the world matrix stack and edits the top in place. Main-hand swing at `0x5CB7FCD` (`Mob+0x444` attackAnim, `Mob+0x490` previous, `Mob+0x475` swinging, `Mob+0x474`).
- **`ItemInHandRenderer::renderItem` `0x5CA4D80`** `(this, BaseActorRenderContext*, Actor*, ItemStack const*, bool, bool, bool, bool)`. **View model:** if `r8 == localPlayer` and the return address is `base+0x5CB9081`: `ms = *(void**)(*(void**)(rdx+0x28)+0x18)`; `top = *(float(**)[16])(*(void***)(ms+0x48) + ((*(u64*)(ms+0x58) + *(u64*)(ms+0x60) - 1) & (*(u64*)(ms+0x50) - 1)))`; save 64 bytes, post-multiply translate/rotate/scale, set `ms+0x78 = 1`, call the original, restore.
- **Swing speed:** `Mob::getCurrentSwingDuration` `0x377EFD0` `int(Mob*, bool offhand)` (default 6; haste/conduit subtract, fatigue adds). Override only when `rcx == localPlayer` and the caller is `LocalPlayer::updateAttackAnim` `0x20653D0` (or `Mob::updateAttackAnim` `0x3782B20`). Leave `LocalPlayer::swing` `0x2066CF0` alone (it decides when a swing may start and tells the server).

## 5. Dropped items (high)

**`ItemActorRenderer::render` `0x5EEE710`** (vtable `0x104FBAC0`; ActorType `0x40`): `t = (age +0x480 + a) * 0.05`; bob `0.1*sin(2t + bobOffs +0x48C) + 0.1`; spin about +Y at `0x5EEEC52..0x5EEEC94`; `+0x498 != 0` skips bob/spin; then `0x5EEE300` calls `renderItem 0x5CA4D80`.
**Item physics:** in the renderItem hook with the return address inside `0x5EEE300`, rebuild the world-matrix top (keep x/z and scale; own y and rotation).

## 6. Enchantment glint colour (low, not answered)

Legacy extractor `0x48CBBF0` writes uniform "GlintColor" (two floats) at `0x48CC354`; batched `0x48D3C10` writes the constant `(1,1,0,0)` at `0x48D63F7`. Probably strength/speed, not RGB; the colour comes from the glint textures. Recommendation: a resource-pack texture swap.

## 7. Particles (high)

- Typed particles: **`0x386BB20`** = listener vtable `0x1043C7D0` slot 4 `(this, ParticleType edx, Vec3 const& pos, Vec3 const& dir, int data, ...)`.
- Data-driven: **`ParticleSystemEngine::addEmitter` `0x3863EB0`** `(engine, EmitterHandle* out, name, Transform*, MolangVariableMap&&)`; wrapper `spawnParticleEffect 0x3830110`; crit hits `0x381DE30`.
- Hide: skip the original (zeroed handle from `0x3863EB0`; return 0 from `0x386BB20`). Multiply: call N times (copy the Molang map per call).
- Render side: "(new)" `0x3865280` → `0x38653C0`; "(old)" `0x3831570` → `0x38316D0`; option `0x117`.

## 8. Render toggles

| What | Skip function | Or dev option |
|---|---|---|
| Sky, sun, moon, stars | `0x5CF27F0` | `0x118` |
| Weather | `0x5DF20A0` | `0x119` |
| Particles | `0x3865280` + `0x3831570` | `0x117` |
| Entities | `0x32FA290` and `0x5F52510` | `0x115` |
| Terrain / HUD / Hand | — | `0x114` / `0x11A` / `0x11B` |

Dev options are read every frame in `0x5CFFC70` and `0x5D27C00`; probably not saved (check options.txt).

## 9. Nametags (high)

`NameTagRender::renderOne 0x365E1E0` `(ScreenContext*, Vec3 const* camPos, NameTagRenderObject* r8, ?)`: the string at `+0x00` is only split for line count; the letters are a pre-built text mesh (`+0x20`), submitted by `insertMesh 0x365DE60`. **A render-time rename does not change the text**; rename the actor's NAME data instead. Colour: `*(float4*)(obj+0x30)`, editable in a pre-hook. World position `+0x50..+0x58`, scale `+0x5C`.

## 10. Capes (low)

Cape images come with each player's serialised skin (JSON reader `0xE07AC0`, other reader `0xA131240`); skin packs in `SkinRepository 0x5C2D730`; `query.cape_flap_amount` in `0xA1F9000`. The cape image → render texture step was not mapped.

## Not found / open

Legacy hurt colour and overlay uniform write; GlintColor meaning; nametag text-mesh builder; cape texture choice; movement input to block for freecam; nametag background pass.
