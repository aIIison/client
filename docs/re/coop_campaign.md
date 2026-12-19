# The coop campaign's engine needs

What the recorded partner (docs/recorded-partner-plan.md, "Engine and RE needs") needs from the
game for a coop campaign run: E5, a player's model faded out and in on this client alone (#1419).
E2 (a player held by a sequence) and E4 (the coop level change) come in a later PR of #1419; the
Linux side of everything here is #1423.

Found with REA (Ghidra 12.2) in:

| OS | File | SHA-256 |
|---|---|---|
| Windows | `portal2/bin/client.dll` | `643505815f0d6da5cf560cf1e623c42b8f02023f040a232f7d300abcfa7d8a8f` |
| Linux | `portal2/bin/linux32/client.so` | not read for this note (#1423) |

Evidence: `research/rea/coop_campaign_fade_1419.evidence.json`.

## E5: a player's model faded on this client alone

Catch up moves the partner where the runner is; the "no pops" rule wants the move unseen, so the
partner's model fades out over 0.3 s, moves, and fades back in. The fade must not change what the
game sends, what the server has or what a demo records.

**The answer:** every client entity has an **alpha property** (`CClientAlphaProperty`, the public
Alien Swarm SDK's `IClientAlphaProperty`): the client's own record of the alpha, render mode and
render effect it draws the entity with. It is not a networked field and nothing reads it but the
client's drawing. `src/engine/coop_campaign.cpp` (`PlayerFade`) sets only that, on the three
entities that draw a player: its model, the weapon it holds and that weapon's clone (below). Each
gets render mode 2 (see-through, as the ghost uses) and its own alpha times the fade. The
entities' networked fields (`m_clrRender`, `m_nRenderMode`, `m_nRenderFX`) are never written, so
the server, its packets, a demo and this client's commands are exactly as without the fade.

### `client_unknown_alpha_property_slot` (existing, re-checked)
- **Module:** `client.dll`
- **Function:** `IClientUnknown::GetClientAlphaProperty`: `0x1006d1f0`, `mov eax, [ecx+0x48c]; ret`.
  The alpha property lives at `+0x48c` of every `C_BaseEntity`: the colour proxy, SetRenderMode,
  SetRenderFX and the entity's reset all call through `[this+0x48c]`.
- **Used by:** `src/engine/interfaces/temp_models.h` (`sdk::IClientUnknown`, now shared by the
  ghost's temporary model and a player entity), `coop_campaign.cpp`.
- **Signature:** none: vtable slot 9 (Windows) and 10 (Linux), unchanged from docs/re/ghost.md.
- **Confidence / status:** observed; verified in game on Windows (below).

### `IClientAlphaProperty` slots 1 and 2 (existing, re-checked)
- **Function:** `CClientAlphaProperty`'s vtable at `0x10768818` (its locator `0x108e97c4` names
  `.?AVCClientAlphaProperty@@`):
  - slot 1 `0x100dd470` **SetAlphaModulation( alpha )**: one store, the byte at `+0xe`;
  - slot 2 `0x100dd4e0` **SetRenderFX( fx, mode, start, duration )**: packs the effect (5 bits)
    and mode (4 bits) into the word at `+0xa`; the start and duration are kept when the effect is
    the same and start is `FLT_MAX`. The fade passes the entity's own effect and `FLT_MAX`, as the
    game's own SetRenderMode does, so an effect's timing is never restarted.
  - Both only store into the property: no call, nothing networked.
- **Signature:** none: `IClientAlphaProperty::set_alpha_modulation_slot` and `set_render_fx_slot`,
  the public SDK's order. Linux: unverified (#1423); the ghost calls the same slots there.
- **Confidence / status:** observed; verified in game on Windows.

### The render fields: `m_clrRender`, `m_nRenderMode`, `m_nRenderFX`
- **Function:** `DT_BaseEntity`'s receive table, built at `0x10075bd0`. Found by the client's own
  tables at runtime (`recv_prop_offset` on `CPortal_Player`), never a literal offset. In this build:
  `m_clrRender` `+0x6c` with the proxy `0x10075b80`, `m_nRenderFX` `+0x352` and `m_nRenderMode`
  `+0x353` with no proxy.
- **When the game itself writes the alpha property:**
  - the `m_clrRender` proxy `0x10075b80` writes the four bytes and calls SetAlphaModulation only
    when the received alpha differs from the entity's field;
  - PostDataUpdate (`0x10079780`, on the networkable part, `this - 8` is the entity) calls
    SetRenderFX only when the received render mode differs from the one before the update
    (`+0x368`);
  - SetRenderMode `0x10070220`, SetRenderFX `0x10070270` and the colour setter `0x10073c50`
    (game code: map inputs, effects) write the field and then the property;
  - the entity's reset `0x100770b0` makes a new property and writes 255 alpha and mode 0;
  - **observed in game, writer not pinned down statically:** inside the client's own
    `FrameStageNotify( FRAME_RENDER_START )` (stage 5) a player's render effect and mode on the
    property go back to the entity's own (0, 0) every frame; the alpha byte is left alone. A
    probe that read the property's word `+0xa` after each stage saw mode 2 set before stage 5 and
    mode 0 after it, on every frame (2026-12-19).
  So `EngineBridge::FrameStageNotify` calls `fade_frame` **after** the original
  `FRAME_RENDER_START` returns: after the frame's packets and the game's own render start, before
  anything is drawn (the views are drawn between stage 5 and `FRAME_RENDER_END`).
- **Why mode 2 and not the alpha alone:** `CClientAlphaProperty::ComputeRenderAlpha` (`0x100dda40`,
  called by the leaf system for every renderable) returns 255 for render mode 0 whatever the alpha
  byte is, the alpha byte for any other mode, 0 for modes 6 and 10, and the effect's own fade for
  effects 11 to 18. The leaf system (`0x100e2e30`, `0x100e5de0`) drops a renderable whose alpha is 0
  and draws one below 255 in the translucent pass with that blend. A probe confirmed the player's
  leaf record (`ClientLeafSystem002`, records of `0x4c` bytes at `+0x24`, the renderable's
  `RenderHandle()`) points at the same alpha property the fade writes.
- **Giving it back:** once a fade in ends, the property gets the entity's own effect, mode and
  alpha, as the setters above leave it. `EngineBridge::remove_hooks` does the same.
- **Confidence / status:** observed (static, plus the in-game probes above); checked in game
  below.

### `weapon_clone`: the gun in a player's hands (new)
- **Module:** `client.dll`
- **What:** the third-person portal gun is not drawn by the weapon entity (`CWeaponPortalgun`, whose
  leaf handle is `0xffff`: not a renderable) but by a client-only `C_CombatWeaponClone` (RTTI
  `.?AVC_CombatWeaponClone@@`, vtable `0x1074ddd4`, at client entity indices past the networked
  ones: 2051 and 2052 in Solo Co-op). A probe listed every client entity and its RTTI name to find
  it: fading the weapon left the gun drawn.
- **Function:** C_BaseCombatWeapon's data-changed handler `0x1006c0f0` (on the networkable part,
  `this - 8` is the entity) makes the clone with `0x10097dd0` and keeps it at `this[0x391]`, the
  entity's **`+0xe4c`**; it frees it and writes 0 there when the clone isn't wanted. The clone's
  update `0x10097f70` keeps the weapon at its `+0xdb8` and copies the weapon's alpha byte (alpha
  property `+0xe`) and fade distances into its own alpha property once a frame, never the render
  mode, so the clone needs mode 2 of its own.
- **Used by:** `EngineBridge::weapon_drawn` (`coop_bridge.cpp`): the pointer at the held weapon's
  `+weapon_clone`, null when there is none.
- **Signature:** none: an offset in `engine_signatures_t::weapon_clone`, Windows `0xe4c`. Linux:
  not found yet (#1423); 0 there, so a faded player's gun stays drawn on Linux.
- **Confidence / status:** observed (static and runtime: the clone's RTTI name from a probe, and
  the captures below show the gun fading with the robot).

### Which entity
Player 0 (blue) is client entity 1 and player 1 (orange) entity 2, in Solo Co-op, for a coop host
and for a guest; its weapon is `m_hActiveWeapon` from the client's table. The fade is set on
whichever entities are there each frame, so a level change (new entities) keeps it, and a weapon
the player stops holding is given back.

### Checked in game
`tests/game/coop_campaign_fade.ps1` (hidden, Windows, 2026-12-19), Solo Co-op on Doors, recording
a demo, blue looking at orange: both robots fade out and in a frame at a time over 0.3 s
(`p2sr_debug_fade trace` logs the alpha set each frame), each with its gun and the gun's clone; on
every live frame the render fields the client received for the robots and their guns, and the
server's own for the robots (`m_clrRender` alpha, `m_nRenderMode`, `m_nRenderFX` from the
player's data map), stay the same; the demo, played back, carries the same fields on every frame
and shows nothing faded; and nothing under the game install changed. The captures
(`logs/coop_fade_*.bmp`) show orange whole, see-through with its gun, gone with its gun, and whole
again. A blue arc effect at orange's feet stays drawn while orange is gone: it is not one of the
entities above (a particle effect, also there before the fade) and is left for Catch up's own PR to
judge.

**Risks:** a game update that moves the alpha property slot (the ghost and the fade fail
together; the slot is per OS in the signature files) or the weapon's clone (the gun would stay
drawn; the offset is per OS in the signature files). A render field not found turns the fade off
with a `p2sr_status` line; Catch up then can't move the partner unseen.
