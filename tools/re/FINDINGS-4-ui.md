# FINDINGS-4: UI and chat history

*Minecraft.Windows.exe 1.26.70.3, static only*

All 43 entries in `sigs-1.26.70-ui.json` pass `sigcheck.py` (42 function patterns, 1 call-site instruction).

- Confidence: **high** = read directly in code; **medium** = consistent evidence; **low** = guess.
- Vtable slot numbers are 0-based (slot × 8 = byte offset).
- Everything here runs on the client thread. Call or modify only from hooks on that thread: GuiData / HUD tick, `ScreenView::setupAndRender`, or the container screen tick. Wrap all reads in SEH.

## 1. Chat history (GuiData)

### 1a. Entry type ("ChatMessageEntry", 0x118 bytes)

Constructor 0x1C0D190, destructor 0x1C0C940, move-assign 0x1C406A0.

| Offset | Field | Conf. |
|---|---|---|
| +0x00 | u32 type (same codes as GuiMessage: 1 chat, 2 raw, 3 translated, 4 system, 5 whisper, 6 textObject, 7 textObjectWhisper, 8 announcement) | high |
| +0x08 | `std::string` raw message | high |
| +0x28 | `optional<string>` raw filtered message (engaged byte +0x48) | high |
| +0x50 | `std::string` from GuiMessage+0x70 (passed to text-to-speech) | medium |
| +0x70 | `std::string` author | high |
| **+0x90** | **`std::string` displayed line**: `"<"+author+"> "+message`, or just the message when there is no author. HUD and chat screen both draw this | high |
| **+0xB0** | **`optional<string>` filtered displayed line** (engaged byte **+0xD0**). Used instead of +0x90 when the filter flag is on and it is non-empty | high |
| +0xD8 | `std::string` from GuiMessage+0x98 (probably the XUID) | medium |
| +0xF8 | u16 from GuiMessage+0xD9 | medium |
| +0xFA / +0xFB | u8 from GuiMessage+0x94 / +0x95 | medium |
| **+0xFC** | **float remaining lifetime in seconds** (default 10.0); `GuiData::tick` subtracts real time | high |
| **+0x100** | u8 "already pushed to the HUD" (HUD tick writes word 0x0101 to +0x100) | high |
| +0x104..+0x117 | zeroed by the constructor, use unknown | low |

There is no "time added" field; a client that wants timestamps keeps its own.

### 1b. GuiData fields

- +0x178/+0x180/+0x188: `vector<Entry>` chat history. `_addToMessageList` 0x1C0C0C0 does `emplace_back`, then erases from the front while size > 100.
- +0x190/+0x198: second `vector<Entry>`, same lifetime tick, cleared with the first; filled by 0x1C0CBF0; purpose unknown.
- +0x140..+0x160: delayed-message deque; `GuiData::tick` 0x1C0ACC0 pops it into `_addToMessageList`.
- +0x7E: "HUD has taken the full list" flag (set by ScreenModel 0x15ECA60, reset by the clear functions).
- +0xAE0: tick timestamp. +0xAE8: `std::list` of per-sender entry vectors. +0x98: IClientInstance*.

### 1c. How the text reaches the screen

**HUD:** `HudScreenController::tick` 0x6765480 (ScreenController vtable slot 2, vtable 0x1053F4C0).
- Gets the list with `ScreenModel::getGuiMessages` 0x15EC680 (ScreenModel = `hud+0xD48`; returns `&GuiData+0x178`).
- For each entry with `+0x100==0`, `+0xFC>0` and filter 0x15EC510 → 0x1C19EF0: text = `hud+0x1116 ? (+0xB0 if non-empty) : +0x90`; calls `_addChatItem` 0x677C550 `(hud, const std::string* text, float lifetime xmm2)`; creates a `chat_grid_item`/`chat_item` control holding its own copy.
- If `hud+0x1115==1` or `hud+0x11B0==1`, it calls `_refreshChat` 0x67692D0 instead (clears `"chat_item_factory"` and re-adds every live entry); both flags are then cleared.

**Chat screen:** 0x1660830 rebuilds from the same vector and also reads +0xB0 / +0x90.

### 1d. Timestamp prefix

1. Hook `GuiData::_addToMessageList` 0x1C0C0C0: `void(GuiData* gd, Entry* tmp, int)`. Call the original first.
2. `e = *(u8**)(gd+0x180) - 0x118` is always the new line (trim removes from the front). Also covers delayed lines.
3. Build `"[HH:MM] " + old` in your own NUL-terminated buffer, then `std::string::assign(const char*)` 0x8B33F0 `(std::string* self, const char*)` on `e+0x90`; same on `e+0xB0` when `*(u8*)(e+0xD0)==1`. Alternatives: `assign(const std::string&)` 0x4BE980, `assign(string_view*)` 0x2B480.
4. The HUD picks the text up on its next tick, the chat screen when it rebuilds. Logging/TTS inside `_addToMessageList` keep the unprefixed text.

**`std::string::_Reallocate_for` 0x8D3000** `(self, newSize, r8 unused, const char* src)`: always allocates a new buffer through the global allocator at .data 0x138E3BF8 (vtable +0x08); capacity = max(newSize|15, cap×1.5); memcpy + NUL, then frees the old buffer with sized delete 0x100BAE10 (only if cap ≥ 16). Aliasing the old buffer is safe. The assign wrappers choose in-place vs reallocation. (high)

### 1e. Clearing the chat

**(A) `GuiData::clearMessages` 0x1C116D0 `void(GuiData*)`** (high): called on StartGame / disconnect. Destroys every entry of +0x178 and +0x190, resets the delayed queue, +0x7E, the +0xAE8 list, +0x2E8..+0x318, and calls 0x6670790(gd+0x200), which **also clears titles/subtitles**.

**(B) Chat only:** for each `e` in [+0x178, +0x180) call `~Entry` 0x1C0C940(e); then `*(gd+0x180) = *(gd+0x178)` and `*(u8*)(gd+0x7E) = 0`.

**Player lines only:** `GuiData::removePlayerChatMessages` 0x1C118B0 removes types {1,5,7,8} (medium).

**HUD copies:** after A or B, set `*(u8*)(hud+0x11B0)=1` in a `HudScreenController::tick` pre-hook, or call `_refreshChat` 0x67692D0(hud). Otherwise lines fade out normally. (medium)

## 2. HUD controls (JSON UI)

### 2a. UIControl (make_shared block 0x158, object at block+0x10, size 0x148, default name "Undefined")

| Offset | Field | Conf. |
|---|---|---|
| +0x00/+0x08 | `weak_ptr` to itself | high |
| **+0x10** | Vec2 cached absolute position (valid when +0x18 bit 0 clear) | high |
| **+0x18** | u8 flags: bit 0 = position dirty; **bits 2-3 = visibility** (bit 2 = own visible flag; fully visible needs both). Default 0x6D | high |
| +0x19 | u8 flags (`propagate_alpha`, `clips_children`, `allow_clipping`, `enable_scissor_test`) | high |
| **+0x20** | **`std::string` control name** | high |
| **+0x40** | **Vec2 position relative to parent** | high |
| **+0x48** | **Vec2 size** | medium-high |
| +0x60 | float alpha | high |
| +0x68 | int layer | high |
| **+0x88/+0x90** | `weak_ptr<UIControl>` parent | high |
| **+0x98/+0xA0/+0xA8** | `vector<shared_ptr<UIControl>>` children (stride 0x10) | high |
| +0xB0 | u64 component bitmask | high |
| +0xB8.. | `vector<unique_ptr<UIComponent>>` | high |

Functions:
- `_updateCachedPosition` 0x5E408F0 `(c)`: `c+0x10 = parent.abs + c+0x40`; clears bit 0. (high)
- `_markPositionDirty` 0x5E40A00 `(c)`: sets bit 0 on `c` and descendants. (high)
- `setVisible` 0x5E40A40 `(c, u8 state, bool r8, bool r9, bool [rsp+0x20])`: callers pass `state = ((c[0x18]>>2)&2) | visible`, `r9=1`, `[rsp+0x20]=1`. (high)
- `setEnabled` 0x5E40E20, `invalidateLayout` 0x5E440C0 (medium). JSON base loader 0x5E5D9C0.

### 2b. Reaching the tree

- `UIScene::render` 0x64436D0 (vtable 0x10522330 slot 19) calls `ScreenView::setupAndRender` 0x6427070 `(ScreenView*, MinecraftUIRenderContext*)` every frame per visible screen. `UIScene+0x40` = ScreenView*.
- `VisualTree* = *(ScreenView+0x50)` (displacement read from `_getScreenComponent` 0x6433680 at match+9). Root `UIControl* = *(VisualTree+0x08)`.
- Walk children depth-first comparing names at +0x20 (MSVC string: size +0x30, inline when cap +0x38 < 16).

Control names (from Flarial's modules, check here): chat `chat_panel` (bg `chat_background`), hotbar group `centered_gui_elements_at_bottom_middle`, scoreboard `sidebar`, boss bars `boss_health_grid`, title `hud_title_text`. HUD root name unknown (`hud_screen` expected).

### 2c. Moving a control

In the `setupAndRender` pre-hook on the HUD tree: find C and parent P; if `P[0x18] & 1` call 0x5E408F0(P); `rel = wantedAbs - *(Vec2*)(P+0x10)`; if `C+0x40 != rel`, write it and call 0x5E40A00(C). Layout re-runs rewrite +0x40, so also hook 0x5E408F0 and re-apply for targets.

### 2d. Hiding a control

`setVisible(C, (C[0x18]>>2)&2, 0, 1, 1)`, re-applied every frame; or move it off-screen; or set size +0x48 to (0,0).

## 3. Scoreboard sidebar (client only)

- `Level::getScoreboard` 0x2B261F0 = `mov rax,[rcx+0x490]; ret` (Level vtable slot 363). Client scoreboard vtable 0x104D5100.
- Display slots: `unordered_map<string, DisplayObjective>`; `getDisplayObjective` 0x53EB8B0 `(sb, const std::string& slot)` (found through its call site in 0x6877BC0).
- **Clear once:** `sb->vtbl[2](sb, &std::string("sidebar"))` → `Scoreboard::clearDisplayObjective` 0x53EE880 (same as the client's RemoveObjectivePacket handler). Scores stay; the server can show it again.
- **Persistent hide:** hook `isSidebarVisible` 0x6877BC0 `bool(helper = [HudScreenController+0xE28])` and return 0. (medium-high)

## 4. Container screens (ContainerScreenController, "CSC")

Same vtable layout in about 22 container-screen vtables (e.g. 0x10334330).

| Slot | Function | Notes | Conf. |
|---|---|---|---|
| 2 | tick 0x1673CF0 | some subclasses override (0x1426E60) | high |
| 53 | `_handleTakeAll` 0x1676410 | `(csc, const std::string& coll, int slot)` | medium |
| 54 | `_handlePlaceAll` 0x16765B0 | same args; vanilla item-lock check | medium |
| 55 | `_handlePlaceOne` 0x1676840 | same args | medium |
| 56 | 0x16769E0 | `int(csc, coll, slot, bool all)` | medium |
| 57 | **`_onContainerSlotHovered`** 0x1678160 | copies to **`CSC+0x1048` (std::string collection)** and **`CSC+0x1068` (int slot, −1 = none)** | high |
| 58 | `_getSelectedSlotInfo` 0x16787A0 | | medium |

Collection names: `hotbar_items`, `combined_hotbar_and_inventory_items`, `inventory_items`, `cursor_items`.

**Number-key swap:** with a CSC open and `CSC+0x1068 != -1`: `vtbl[53](csc, &coll, slot)`; `vtbl[54](csc, &"hotbar_items", N-1)`; `vtbl[54](csc, &coll, slot)`.

**Slot lock:** hook 53/54/55 and skip the original for locked pairs. Drop handlers not found.

**Faster inventory:** no click cooldown in the client; delay is the server round trip (Flarial works on packets). (medium)

## 5. Player list

Not done here (see FINDINGS-4-gameplay §7).

## Not found / open

Entry +0x104..+0x117; GuiData+0x190 purpose; who writes HUD flags +0x1115/+0x11B0; whether alpha +0x60 hides a control; item-stack manager slot names; container drop handler.
