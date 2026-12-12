# FINDINGS-3: chat, names and death in Minecraft.Windows.exe 1.26.70.3 (static only)

For Auto GG, message logger, compact chat, command/text hotkeys, death logger, nick/nametag.
All 27 entries in `sigs-1.26.70-chat.json` pass `sigcheck.py` (exactly one match each).
Confidence: high = seen directly in code, medium = consistent evidence, low = guess.
Everything below runs on the client main thread. Hook or call it only from there (e.g. inside the `Player::tickWorld` hook from FINDINGS.md).

## 0. How packets reach the client (high)

1.26 packets are cereal-reflected `PayloadPacket<XPayload>`. Packet base (from the TextPacket ctor `0x607AC70`):

| Offset | Field |
|---|---|
| +0x00 | vtable (0 dtor(this, flags), 1 getId, 2 getName -> string_view) |
| +0x08 / +0x0C | int priority (2) / int reliability (1) |
| +0x10 / +0x11 | u8 senderSubId / bool handled (handlers set 1) |
| +0x20 | IPacketHandlerDispatcher* (set by the packet factory) |
| +0x30 | payload starts |

Each packet type has a static dispatcher. Its `handle` is a leaf thunk with no `.pdata` entry:
```
4C 89 C1  mov rcx, r8 ; 4D 8B 01  mov r8,[r9] ; 48 8B 01  mov rax,[rcx]
48 8B 80 xx xx 00 00  mov rax,[rax+slot*8] ; 4C 8B 0D ..  mov r9, guard ; jmp r9
```
The packet factory (e.g. `0x2B726A0` for TextPacket) stores the dispatcher instance. Sig the thunk with its slot bytes and read the disp32 at runtime.

| Packet (id) | Thunk | NEC slot | Client handler (both client vtables) |
|---|---|---|---|
| TextPacket (0x09) | `0x2B965F0` | 249 (+0x7C8) | `0x79D12F0` |
| ChatPacket (0x169) | `0x2B97880` | 19 (+0x98) | `0x79D2C00` |
| DeathInfoPacket (0xBD) | `0x2B97D60` | 70 (+0x230) | `0x79F9080` |
| RespawnPacket (0x2D) | `0x2B96740` | 116 (+0x3A0) | `0x79D4E90` |
| PlayStatusPacket (0x02) | `0x2B963D0` | 251 | `0x79CFF90` |

Client NetEventCallback vtables: `0x1045BEC0` (stored by `0x3EE01A0`/`0x3F1A490`) and `0x105B60C0` (stored by `0x79C1AF0`). They hold the same handlers at these slots.

**Correction to FINDINGS-2 section 5:** the ServerNetworkHandler ctor `0x762F5F0` stores two vtables, `0x105A5A50` (6 entries) and `0x105A5A80` (NetEventCallback). The server TextPacket handler `0x7635EE0` is NEC slot 249, not 255. The server ChatPacket handler `0x7637DD0` is slot 19.

## 1. Incoming chat

### 1a. TextPacket layout (high)

`sizeof = 0xF8` (dtor `0x1612150`). From the ctor `0x607AC70`, builder `0x607E710` and the schema strings in `0x6072570` ("Localize?", "Body", "Sender's XUID", "Platform Id", "Filtered Message", "Message Type", "Player Name", "Message", "Parameter List", "Queue?"):

| Offset | Field |
|---|---|
| +0x30 | bool localize (message is a translation key; the client runs I18n) |
| +0x38 | std::string xuid |
| +0x58 | std::string platformChatId |
| +0x78 | std::optional<std::string> filteredMessage (engaged byte +0x98) |
| +0xA0 | body variant; every alternative starts with u8 type at +0xA0 |
| +0xE8 | u8 variant index (0xFF = valueless) |
| +0xF0 | int serialization mode (5) |

| Index | Alternative | Types | Fields |
|---|---|---|---|
| 0 | MessageOnly | raw 0, tip 5, systemMessage 6, textObjectWhisper 9, textObject 10, textObjectAnnouncement 11 | +0xA8 message |
| 1 | AuthorAndMessage | chat 1, whisper 7, announcement 8 | +0xA8 author, +0xC8 message |
| 2 | MessageAndParams | translate 2, popup 3, jukeboxPopup 4 | +0xA8 message/key, +0xC8 std::vector<std::string> params, +0xE0 bool |

Type names come from the schema. The index/type pairing is the 1.21.130 protocol's, and the client handler agrees with it. Read the type at +0xA0 regardless of index.

### 1b. ClientNetworkHandler::handle(TextPacket) = 0x79D12F0 (high)

`void(ClientNetworkHandler* rcx, NetworkIdentifier const* rdx, TextPacket const* r8)`; `[this+0x60]` = IClientInstance*.
```
079D1316  movzx eax, byte [r8+0xE8] ; cmp al,0xFF          ; variant index
079D1333  cmp byte [r8+0xA0], 1                           ; chat
079D1394  mov byte [rsi+0x11], 1                          ; handled
079D1398  cmp byte [rsi+0x30], 0                          ; localize -> I18n (global 0x139A8038, vtbl+0x88)
079D17BD  ci->vtbl[+0xAD0]()->vtbl[1](type, author, &xuid, &platformId)   ; blocked/filter check
079D17DD  switch(type) via jump table 0x105B6DBC
```
Each case calls `ci->vtbl[+0x5F0]` (getGuiData), then:

| Type | GuiData function | GuiMessage type |
|---|---|---|
| raw | `0x1C12F40` displayRawMessage | 2 |
| chat | `0x1C13980` displayChatMessage(author, msg, filtered, xuid, platformId, u16) | 1 |
| translate | `0x1C14650` (text already localized) | 3 |
| popup / jukeboxPopup / tip | `0x1C17F10` / `0x1C181E0` / `0x1C17D30` (HUD, not chat) | - |
| systemMessage | `0x1C14A00` displaySystemMessage | 4 |
| whisper | `0x1C14ED0` | 5 |
| announcement, textObjectAnnouncement | `0x1C17520` | 8 |
| textObject | JSON resolve `0x2931890` then `0x1C16A10` | 6 |
| textObjectWhisper | `0x1C16EB0` -> `0x1C16F90` | 7 |

Use this hook for raw data: the author, untranslated keys and params (death messages are `translate`, key `death.*`), and the xuid. Chat over 512 chars is dropped before display.

Signed chat: `ClientNetworkHandler::handle(ChatPacket)` `0x79D2C00` verifies the Chat Service signature (strings "Displayed", "DroppedUnverified", "DroppedUnknownSender") and shows accepted lines with `GuiData::displayChatMessage` (call at `0x79D3D67`). The ChatPacket payload is not mapped.

### 1c. Every chat line, readable: GuiData::_displayMessage = 0x1C0E1B0 (high)

`void(GuiData* rcx, GuiMessage* rdx, int r8d)`. Ten callers: all the display functions above plus `0x1C14040` and `0x1C1A170`. That covers player chat (TextPacket and ChatPacket), raw, translated (already I18n'd), system, whisper, resolved JSON, announcements and local client messages. r8d is 4 except from displaySystemMessage (forwards its own).

GuiMessage (ctor `0x1C13250` from a parameter block of the same layout, dtor `0x1C11490`):

| Offset | Field |
|---|---|
| +0x00 | u32 type: 1 chat, 2 raw, 3 translated/localized, 4 system, 5 whisper, 6 textObject, 7 textObjectWhisper, 8 announcement |
| +0x08 | std::string author (chat/whisper) |
| +0x28 | std::string message |
| +0x48 | std::optional<std::string> filtered (engaged +0x68) |
| +0x70, +0x98, +0xB8 | std::strings (xuid / platform id / extra; +0x98/+0xB8 used by the blocked-player check) |
| +0x90 | float lifetime (10.0) |

The function moves +0x28 and +0x70 out (`mov byte [r15+0x28],0; size 0; cap 0xF`). Copy them before calling the original. Chat display: `"<" + author + "> " + message` for type 1.

Other fields:
- `GuiData+0x98` = IClientInstance*.
- `GuiData+0x178/0x180/0x188` = std::vector of 0x118-byte chat entries, trimmed to 100 in `0x1C0C0C0` (medium). The entry layout isn't mapped; `entry+0x50` goes to a ClientInstance TTS call and is probably the formatted line (low).
- Compact chat: drop duplicates in the hook (skip the original). Edit the last entry only after calibrating its layout.

### 1d. Local "add a message to my chat" (high)

- `LocalPlayer::displayClientMessage` = `0x35B0110`, virtual slot 197 of the LocalPlayer vtable `0x10428D40`. `void(LocalPlayer*, std::string const& msg, std::optional<std::string> const& filtered)`.
  - It reads `[this+0xDB0]` (IClientInstance*), calls getGuiData, then `displayRawMessage(gd, msg, filtered, 0, 0)`.
  - Local only. Pass a 0x28-byte nullopt (byte +0x20 = 0).
- Lower level: `GuiData::displayRawMessage` `0x1C12F40` `(GuiData*, msg, filtered, u16 r9w, bool [rsp+0x20])`.
- `GuiData::displaySystemMessage` `0x1C14A00` `(GuiData*, msg, filtered, std::string const& extra (""), int [rsp+0x20] (4))`.
- GuiData* = `*(ClientInstance+0x678)` (getGuiData `0x7969380`); its non-owner control block is at GuiData+0x30.

## 2. Outgoing chat and commands

### 2a. What the game does (high)

`ChatScreenController::_sendChatMessage` `0x1661010` (text box std::string at `this+0xD60`, screen model at `this+0xD48`):
```
00166124F  cmp byte [rax], 0x2F     ; '/'
0016612F7  call 0x77082B0           ; command (text, NonOwnerPointer<IClientInstance> from model+0x48..0x58)
001661323  call 0x15EA060           ; chat: ScreenModel::sendChatMessage(model, text)
```
(`[this+0xDB3]` routes to `0x2E377D0`/`0x2E37670` instead, probably another channel; low.)

`ScreenModel::sendChatMessage` `0x15EA060` `bool(ScreenModel*, std::string const& msg)`:
- Rate limits and restrictions; local errors go through `0x15E9CD0` -> displaySystemMessage.
- **Managed (signed) chat** when `[this+0x198]` is valid and `[[this+0x1A8]+0x200] == 1`: signs with ManagedChatClient and sends a ChatPacket ("chat.managedChat.signInRequired" if not signed in).
- **Legacy** otherwise:
```
0015EA3A3  lp = ci->vtbl[+0x68]()              ; getLocalPlayer
0015EA3DE  author = lp+0xC00                   ; player name
0015EA8BF  call 0x607E100                      ; TextPacket::createChat
0015EA8F8  ps = ci->vtbl[+0x840]()             ; getPacketSender (= [ci+0x200])
0015EA91A  ps->vtbl[+0x10](ps, &pkt)           ; send
```
The server drops legacy chat TextPackets on Managed Chat sessions (string in the server handler).

### 2b. Safe calls for the client

**Commands (high): `0x77082B0`** (`ClientCommandRunner::execute`, our name). `bool(std::string const& line /*with '/'*/, NonOwnerPointer<IClientInstance>* tmp)`.
- `tmp` is a by-value 24-byte temporary `{ControlBlock* cb; ctrl*; IClientInstance* ptr}` that the callee destroys. It checks `*(u8*)cb != 0`, reads `ptr`, then zeroes the temp and releases `ctrl` only if non-null.
- Safe fake: `cb` -> a static byte `1` living as long as the DLL, `ctrl = nullptr`, `ptr = ci`.
- It tries client commands, then `MinecraftCommands::requestCommandExecution` `0x26EFC60` (version 0x39). On a remote server that builds a CommandRequestPacket (`0x8990AA0` + ctor `0x898CD60`) and sends it via `level->vtbl[+0xA40]()->vtbl[+0x10]`.
- Returns 1 if handled; errors are shown locally.

**Chat text (high, legacy path), the same as `0x15EA060`:**
1. `lp` from the tickWorld hook (`*(void**)lp == base+0x10428D40`); `ci = *(void**)(lp+0xDB0)`.
2. `TextPacket::createChat` `0x607E100` `(TextPacket* out /*0xF8, 16-aligned*/, std::string const& author, std::string const& msg, std::optional<std::string> const& filtered /*nullopt*/, std::string const& xuid [rsp+0x20], std::string const& platformChatId [rsp+0x28])`.
   - The builder `0x607E710` stores arg 5 at +0x38 and arg 6 at +0x58.
   - author = `*(std::string*)(lp+0xC00)`; empty xuid/platformChatId is accepted (Flarial does the same).
3. `ps = ci->vtbl[264](ci)` (or `*(void**)(ci+0x200)`); `ps->vtbl[2](ps, out)`.
4. `out->vtbl[0](out, 0)` (destroy, don't free).

Doesn't work on Managed Chat sessions (detect: ManagedChatClient `+0x200 == 1`; no static path from ClientInstance to it was found). Alternatives:
- `0x15EA060` with a live ScreenModel captured by hooking `0x1661010` (`this+0xD48`) while the chat screen exists (medium).
- `Social::Chat::sendGlobalChat` = `0xF80210` `(NonOwnerPointer<ManagedChatClient>*, IClientInstance&, std::string const&)` (medium, from its lambda funcsig).

**Intercepting what the player types:** hook `0x1661010` and read `this+0xD60` first, or hook `0x15EA060` (chat, rdx) and `0x77082B0` (commands, rcx).

## 3. Names

**Player name (medium-high): `Player+0xC00` std::string** (size +0xC10, cap +0xC18).
- It is the chat author in `0x15EA3C9`, copied by the server TextPacket/ChatPacket handlers (`0x76364F7`), and read in 37 functions.
- **Never modify it:** the legacy chat path sends it as the TextPacket author (BDS ignores it, other servers may not).

**Actor name tag (medium):** inlined getNameTag in the actor save code, `0x1BCD748` (sig `Actor.nameTagRead`):
```
mov rax,[actor+0x150]                ; SynchedActorData* (disp32 at match+4)
mov ecx,[rax+8]; mov rax,[rax]; sub; and 0x7FFF8; cmp 0x21   ; >= 5 items
mov rsi,[rax+0x20]                   ; items[4] = NAME
call [rsi->vtbl+0x10]; cmp al,4      ; type String
lea rbx,[rsi+0x10]                   ; std::string
```

Client-only nick (medium):
- (a) Rewrite the local player's NAME string. The client never sends actor data, but the server's SetActorData overwrites it, so reapply each tick.
- (b) Edit at render time: `0x365E1E0` gets `r8 = NameTagRenderObject*` (0x90 bytes, std::string text at +0x00, used for line split and background). It is looped by `0x5D34540` (LevelRendererPlayer vtable `0x104F32F0` slot 17) over `frame+0x32C8..0x32D0`. Whether glyphs come from +0x00 or a pre-built object at +0x20 is unconfirmed.
- (c) Replace the real name in GuiMessage +0x08/+0x28 in the `_displayMessage` hook.
- None of these are sent.

**Strings the game frees** must come from the game allocator. Global allocator object pointer at `.data 0x138E3BF8` (vtable +0x08 allocate); sized delete `0x100BAE10`. `0x8D3000` = `std::string::_Reallocate_for(self, newLen, <ignored r8>, const char* src)` (15,504 callers) is a safe assign for growth. In-place edits within the capacity are fine.

## 4. Death

- **`ClientNetworkHandler::handle(DeathInfoPacket)` = `0x79F9080`** (high).
  - DeathInfoPacket (id 0xBD, 0x70 bytes, vtable `0x10428870`): +0x30 std::string cause key, +0x50 std::vector<std::string> params.
  - Handler: `lp = ci->vtbl[+0x68]()`, `I18n::get(key, params)`, stores the result in **`LocalPlayer+0x1178`** (std::string).
  - Sent to the dying player (built with the death TextPacket in `0x3558ED0`).
  - Death logger: after the original, log the time, `lp+0x1178` and the StateVector position.
- **`ClientNetworkHandler::handle(RespawnPacket)` = `0x79D4E90`** (high): +0x30 Vec3, +0x3C u8 state (0 searching, 1 ready, 2 client ready). Use it to close the record.
- Fallback for servers without DeathInfoPacket: translate TextPackets with key `death.*` (1b) whose params include the local name.
- Not used: `LocalPlayer+0x1160` (set by the PlayStatus handler, cleared by Respawn; not a death flag), the classic death screen vtable `0x1053A250` (`0x66D8380`), the OreUI query `0x73DB290`.

## 5. ClientInstance pieces (high)

ClientInstance vtable `0x105B31B0` (requestLeaveGame = slot 6, setupClientGame = slot 430):

| Slot | Offset | Function | Body |
|---|---|---|---|
| 13 | +0x68 | getLocalPlayer `0x7954710` | via `[ci+0x278]` |
| 190 | +0x5F0 | getGuiData `0x7969380` | `[ci+0x678]`, NonOwnerPointer out-param |
| 264 | +0x840 | getPacketSender `0x79720D0` | `mov rax,[rcx+0x200]; ret` |
| 346 | +0xAD0 | `[ci+0xB58]`: chat filter / blocked-player object | |

`LocalPlayer+0xDB0` = IClientInstance* (`0x35B0110`): a static path from the local player to ClientInstance, GuiData and the packet sender.

## Not found / open

Managed Chat send without a live ScreenModel; the ChatPacket payload layout; the GuiData chat-entry layout (0x118); whether the nametag renderer draws from the +0x00 string; player-list (tab) names.

## Runtime checks, in order

1. All 27 patterns match once in memory; the thunk disp32s are 0x7C8 / 0x98 / 0x230 / 0x3A0; the live ClientNetworkHandler `vtbl[249]` == base+`0x79D12F0`.
2. TextPacket hook: log type (+0xA0), index (+0xE8), author/message, params. Expect chat = (1, idx 1) and a death message = (2, idx 2, `death.*`, localize 1).
3. `_displayMessage` hook: log type/author/message before the original. Every visible line should appear once, translated.
4. `*(void**)lp == base+0x10428D40`; `*(lp+0xDB0)` has vtable base+`0x105B31B0`; `*(ci+0x678)` == the GuiData in the hook (`GuiData+0x98 == ci`).
5. `*(std::string*)(lp+0xC00)` is your gamertag; the NAME DataItem matches it.
6. `displayClientMessage(lp, "test", nullopt)` shows a local line.
7. `0x77082B0("/help", fake)` returns 1 in a local world, then on a remote server.
8. Then legacy chat (createChat + sender slot 2) in a local world, then a third-party server. Expect drops on Managed Chat servers.
9. Die in a local world: the DeathInfo hook fires once and `lp+0x1178` holds the message.

Wrap every read in SEH; on failure disable the feature for the session.

## 6. Signed ("managed") chat, found with the in-game self-test (2026-12-11)

- In a signed-in single-player world the server drops our legacy chat TextPacket: the server handler `0x7635EE0` logs "Dropping a legacy chat TextPacket on a Managed Chat session" (string `0x10B84C62`, branch at `0x76360E8`). Commands via `0x77082B0` still work.
- **MinecraftGame owns the managed chat client** (high): `MinecraftGame+0x9F0` = `ManagedChatClient*` (0x220 bytes, ctor `0xF80EE0`), `MinecraftGame+0x9E8` = holder `{vtable 0x10270BF0, +8 control block (alive byte, 1 = alive), +0x10 _Ref_count_base*}`. Set up in `0x1207AB0` (called from the MinecraftGame virtual at `0x12104D0`, vtable slot `0x1031F3B8`). `MinecraftGame::update` `0x11E0CA0` (virtual, `this` only) gives the MinecraftGame pointer every frame.
- Signed chat is on when the control block's alive byte is 1 and `client+0x200 == 1` (the same test `ScreenModel::sendChatMessage` makes at `0x15EA7AF`).
- `Social::Chat::sendGlobalChat` is `0xF80210` `(NonOwnerPointer<ManagedChatClient> const& {cb, ctrl, ptr}, IClientInstance&, std::string const&)`, but it also requires `client+0x148 != 0` and is a separate global channel: it is **not** the in-world chat. In-world signed chat is built inside `ScreenModel::sendChatMessage` `0x15EA060` from the screen model's fields (`+0x48..+0x58` NonOwnerPointer<IClientInstance>, `+0x198..+0x1A8` NonOwnerPointer<ManagedChatClient>), signs with `ManagedChatClient::signMessageAsync` and sends a ChatPacket. Driving that without a live chat screen is not solved; the client reports signed chat and doesn't send.

## 7. Sending chat lines that work with signed chat (2026-12-11, confirmed in game)

- The chat box's own send `ScreenModel::sendChatMessage` `0x15EA060` (`bool(ScreenModel*, std::string const&)`) handles both signed and old-style chat. It reads only these model fields: `+0x20` (from the model context's first entry), `+0x48/+0x50/+0x58` = NonOwnerPointer<IClientInstance> (built by the base constructor `0x2DDEE90` from the client instance's own handle at `ci+8/ci+0x10`), and `+0x198/+0x1A0/+0x1A8` = NonOwnerPointer<ManagedChatClient> (from the context's `+0x78..+0x88`, constructor `0x15E0BD0`). The signing callback (impl vtable `0x1034A1A0`, 0x88 bytes) captures a copy of the client-instance handle and the text, not the model.
- Models of this class carry vtables `0x10311CF0` (+0) and `0x10311DD0` (+8). The HUD's model is alive while you're in a world. The client finds them with a background search of private RW memory, re-checks one on the game thread right before use (both vtables, `+0x58` == the local player's client instance `*(lp+0xDB0)`, live handles at `+0x48` and `+0x198`, chat client at `+0x1A8`) and calls `sendChatMessage` on it. The self-test confirmed the line arrives in a signed-chat world. The return value is not a success flag (the line arrived with 0).
