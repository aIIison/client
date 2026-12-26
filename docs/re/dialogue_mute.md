# Dialogue mute and silent rushes: the mixer's channel paint, ducking and mix groups

The `dialogue_mute` row (#1060) silences the voice lines' mix groups at the engine's mixer. The functions and
the channel are declared in `src/source_sdk/engine/sound.h`; the code is `src/engine/assets/mixer_mute.cpp`, the group names `src/fixes/dialogue_mute.h`. The same detours silence
everything while the client rushes the game (`src/engine/bridge/rush.h`, #1782).

Found with IDA (idalib) on copies of the installed binaries, with the p2decompiled Ghidra export of
engine.dll for names. Every signature was checked to match exactly once in its module
(`find_bytes`); `tests/test_mixer_mute.cpp` (`mixer_mute_signatures`) holds the recorded bytes of
each match.

| OS | File | SHA-256 |
|---|---|---|
| Windows | `bin/engine.dll` | `a9c3aa414a063df575a8bc049dfcaf4841a7351089339f7d2c98ed75ef3d713f` |
| Linux | `bin/linux32/engine.so` | `1825b391ab3ac1c91f7e88d85c1c4c89ba86673a853ebe5d51db69bba75f79f8` |

## How the mixer treats a voice line

- **Mix groups.** `scripts/soundmixers.txt` assigns every sound a set of mix groups by its file
  path (`vo/glados/` → `gladosVO`, `vo/wheatley/` → `wheatleyVO`, …). When a sound starts, the
  channel stores up to 8 mix group ids (ints at channel + `0xbc`, -1 for none). The current mixer's
  per-group volume, mute and solo (what `snd_setmixer` sets) scale the channel's volume when it is
  spatialized (per update, `SND_Spatialize`).
- **Volumes.** A `channel_t` (0x14c bytes, 128 of them in the array S_StopAllSounds names) keeps 24
  floats at `0x18`: 12 target volumes, then the 12 current ones the mixer ramps. The final scalar
  volume is at `0xe0`.
- **The low-volume check frees a quiet line.** Before painting, the mixer builds its channel list
  (Windows 0x10031df0 in the p2decompiled export). A channel whose 24 volumes are all at most 1
  (truncated to int) and whose sound isn't looping is freed (`S_FreeChannel`) unless its mixer asks
  to keep it, and then it is skipped, not painted, so its position stands still. So turning a
  group's volume down to silence (0) can't keep the line running. srconfigs' route stops short of
  that: at `snd_setmixer gladosVO vol 0.01` a GLaDOS line still plays at a level of 4 of 255
  (`snd_print_channels` in `tests/game/dialogue_mute.cfg`), quiet but not silent, and comes back
  when the volume does.
- **Painting.** `MIX_PaintChannels` calls the paint of one channel list for each rate and kind
  (`PaintChannelList`). For each listed channel it calls its mixer's MixDataToDevice (which reads
  the channel's volumes) or, for a channel the list marks inaudible, SkipSamples; either advances
  the sound. A mixer that has finished frees the channel there.
- **Ducking and layers.** After painting, the duck update (`UpdateDucking`) sums the final
  volume (`0xe0`) of every active channel into each of its mix groups, ducks groups marked "is
  ducked" under groups that "cause ducking", and sets each mix layer's amount from its trigger
  groups' sums (`LayerTriggers`: the `*VOLayer` layers duck music and ambience under each voice;
  `inTBeamLayer`, `gelBounceLayer`, `mstrLayer` and others are triggered by non-voice groups).
  `snd_disable_mixer_duck 1` skips the whole update, so it also stops the tractor beam, gel and
  music layers.
- **Lock.** Both the paint and the duck update run with the mixer's CThreadMutex held (the one
  S_StopAllSounds locks; `S_Update_` and the sound thread's loop both lock it around
  `MIX_PaintChannels`, the debug display and the duck update).

## What the mute does

While the row is on or the client rushes the game, both functions are detoured, installed and
removed with the mixer's mutex held. For the row:

- **Paint:** every listed channel in a muted group (a playing channel whose mix group ids include
  one of the resolved ids) has its 24 volumes copied out and zeroed, the original paint runs, and
  the volumes go back to every channel still playing the same sound. The low-volume check ran
  before with the real volumes, so the channel stays in the list and is painted: its mixer advances
  through the sound at volume 0. Spatialization, scenes, captions, lip sync (read from the sound
  data, not the volume), the game's active sounds list and the next frame's checks all see the
  volumes the engine computed. Switching the row off mid-line paints the rest of the line from
  where it is now.
- **Duck update:** each active channel in a muted group reads 0 at `0xe0` for the call, so it adds
  nothing to its groups' sums: the voice layers and voice ducking stay at rest, and every other
  group's triggers work as before.
- **Groups:** the names in `dialogue_mute.h` are looked up with the function S_GetMixGroupIndex
  calls (the warning-free lookup; -1 when a name isn't a group), when the row goes on, and again
  every 512 paints while none was found.

While the client rushes the game (`Rush`), every other channel's volumes are lowered in the same
way, so its sound plays on underneath too:

- **What is still heard:** a menu's sound. Its `CSfxTable` has the UI sound mark (`CSfxTable::ui_sound`), set by the engine's VGUI sound path and by the client for its own menu sounds.
- **The fade** goes by the end time the paint is given, a count of samples at 44100 Hz: out within
  0.04 s, back within 0.3 s. A rush can be over before the mixer paints at all (a demo's skip ahead
  takes one frame), and what started in it plays from then on. So a rush always fades all the way
  out before it fades back.
- **At the end** the detours stay in until the paint has got back to the full volume, and come out in
  the next frame. The dialogue mute keeps them in if it is on.
- **Three reasons**, which can overlap: the wait for a run's start (`EngineBridge::on_game_frame`), a
  takeover's way to its point, and a demo's skip (`CDemoPlayer::SkipToTick`,
  [demo_playback.md](demo_playback.md)). Each is told by the code that rushes, never read from
  `host_timescale`.
- **No higher pitch:** a rush runs more ticks in a frame (`host_framerate`). At a higher `host_timescale` the engine
  also raises every sound's pitch, which was heard for the moment the fade takes.
- **What started in the rush** would be heard all at once after it: 26 channels at once after a takeover. So these sounds
  are stopped from the rush's end until the sound is back, which leaves it silent for them. Kept: a looping sound, one
  longer than 10 s (music, ambience), a voice line (the engine tells no length for it) and a menu's. The next section has how they are told apart.

`tests/game/rush_mute.ps1` counts the silenced paints of each. On Linux the test game runs with
`-nosound`, so its mixer never paints: take that out of the launch line and keep SDL's dummy audio
driver, as in [menu_sounds.md](menu_sounds.md).
With a software graphics driver (WSL has no other) the textures are in the game's own 4 GB, and the whole script ends
with a crash in `libvulkan_lvp.so` once they are full (4,004 MB mapped, `observed`). There, run its parts as games of
their own, on one map each.

## The sounds that started in a rush

`IEngineSoundClient003` (Windows vtable `0x1034610c`) has all it takes. Read with REA in the `engine.dll` above.

| Slot | Function | What it does | Evidence |
|---|---|---|---|
| 3 | `0x100011d0` IsLoopingSound( name ) | finds the sound by its name and asks its source | `ev_51e21674b207` |
| 4 | `0x100013f0` GetSoundDuration( name ) | seconds, 0 when it isn't known | `ev_aa2b51e8d730`, `ev_fb3060ac211d` |
| 14 | `0x10001410` GetGuidForLastSoundEmitted( ) | returns the counter `0x10463820` | `ev_59224591bc25` |
| 16 | `0x10001440` StopSoundByGuid( guid, force sync ) | frees each channel with the guid (`0x10017540`), at once when the sync is forced | `ev_9971c9be25ca` |

- **The guid** is the first int of a channel: the search for one (`0x1000d310`, `ev_b1e52fceaa9d`) compares it over the
  active channels, `0x14c` bytes apart. Each sound that starts gets the next number, so the counter's values at a rush's
  start and end say which sounds are its own.
- **The slots** are in the public SDK's order (Alien Swarm, `engine/IEngineSound.h`), on Linux too: its destructors
  come after them (24 and 25), so unlike a sound source's slots they aren't shifted.
- **Linux** (`engine.so`, vtable `0x7972dc`, static object `0xaafc3c`): the same four slots do the same.

  | Slot | Function | Evidence |
  |---|---|---|
  | 3 | `0x441180` | finds the sound by name (`0x2d83d0`), then jumps to its source's slot 13 (`+0x34`), the loop query |
  | 4 | `0x441380` to `0x3414f0` | samples by rate, as a float in `st0` |
  | 14 | `0x441390` to `0x2d1f10` | returns the counter `0x9fb9fc` |
  | 16 | `0x4413b0` to `0x2d6950` | compares channel `+0x0` over the active channels (`imul 14Ch`), frees them (`0x2fcad0`) |

- **On Linux also:** a start writes the counter's new value to the channel's first int (`0x2d8d70`). Starts can skip
  numbers (`0x2da3b0` counts once more on entry), so a number may belong to no channel. A channel with a sound operator
  stack isn't freed in the call but told to stop (`0x322be0`). An `.mp3` of unknown length counts as 60 s, not 0, so it
  is kept as a long sound.
- **Confidence:** read and seen in game on both. Linux: IDA and `objdump` readings that agree (2026-12-26), and every
  part of `tests/game/rush_mute.ps1` in WSL.

## Signatures

### The paint of one channel list

cdecl: the channel list (an int count, then int16 channel indices at +4), the end time as two
32-bit halves, the list's kind (0 to 2), the sample rate and its divisor.

- Windows `0x100313c0`: `55 8B EC 83 EC 10 B8 44` (the prologue and the start of the load of
  `0xAC44`). Detour prologue 6: `push ebp; mov ebp, esp; sub esp, 10h`.
- Linux `0x2fd100`: `55 89 E5 57 56 53 83 EC 2C A1 ? ? ? ? F3` (the prologue and the load of the
  VProf check).
  Detour prologue 9: `push ebp; mov ebp, esp; push edi; push esi; push ebx; sub esp, 2Ch`.
- Found from the string `MIX_PaintChannels` (its ETW and VProf scopes): its callee (Windows
  0x10031810, Linux 0x2fd860) calls this function for each rate (0x2B11, 0x5622, 0xAC44). Its loop
  indexes the channel array with `imul …, 14Ch`, tests the channel's flags at `0x148`, calls the
  mixer at channel + `0xc` (slots 1 and 2 on Windows; one later on Linux, after the destructor pair),
  and frees a finished channel.

### The duck and layer trigger update

cdecl, no arguments.

- Windows `0x100333c0`: `55 8B EC A1 ? ? ? ? 81 EC 98`; the moved bytes are
  `push ebp; mov ebp, esp; mov eax, [snd_disable_mixer_duck's parent]` (8; absolute address).
- Linux `0x300a20`: `A1 ? ? ? ? 8B 40 30 85 C0 0F 85 ? ? ? ? 55`; prologue
  8: `mov eax, [parent]; mov eax, [eax+30h]`.
- Found as a reader of the ConVar `snd_disable_mixer_duck` (Windows 0x104cd830, registered at
  0x1032ca70; Linux 0xa384a0): of its three readers it is the one that loops the active channel list
  summing the volume at channel + `0xe0` into the mix groups and then over the 16 mix layers (0x884
  bytes each on Linux) setting their amounts. Its callers are `S_Update_` (Windows 0x100106d0) and
  the sound thread (0x100138f0), both inside the mixer mutex, right after `MIX_PaintChannels`.

### The mix group lookup

- Windows `0x10033be0` (S_GetMixGroupIndex): `75 08 56 E8 ? ? ? ? 83 C4 04 83` at `0x10033be5`, the
  call at `+0x03` to 0x10032a00.
- Linux `0x301ba0`: `1C 53 E8 ? ? ? ? 83 C4 10 83 F8 7F` at `0x301ba7`, the call at `+0x02` to
  0x301b30.
- Found from its only string, "Error: MixGroup %s cannot be resolved!". The callee (cdecl, the name)
  walks the group rules (0x78 bytes each, the name at +0, the group id at +0x20) and returns the id,
  or -1; S_GetMixGroupIndex adds the DevWarning for ids above 127.

### Channel layout

The channel array, its count and the active list come from `S_StopAllSounds` (see
[modpacks.md](modpacks.md)). Offsets, the same on both OSes:

| Field | Offset | Evidence |
|---|---|---|
| CSfxTable* | `0x8` | `sdk::channel_t::sfx` |
| volumes, 24 floats | `0x18` | the low-volume check reads `+0x18` and `+0x48` 12 times; the start-of-sound check (Linux 0x2d9360) the same |
| mix group ids, 8 ints | `0xbc` | the per-channel mix volume (Windows 0x10034010, Linux 0x301630) loops `a1 + 188` to `a1 + 220` |
| final volume | `0xe0` | written at the end of SND_Spatialize (Linux 0x2d5cd6); summed by the duck update (`dword_9F0CC0 = channels + 0xe0` on Linux) |
