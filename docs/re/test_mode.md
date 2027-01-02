# Test mode: running console commands

Task 1.8 (#26). The `-p2sr_test` mode runs a script's console commands through the engine
client interface. Format: [README](README.md).

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `portal2/bin/client.dll` | `1b22a5008c10c91215f5c66061ff24dd84e3afb626d60b9d74c600974536f66d` | where the slot was read from |
| Windows | `bin/engine.dll` | `49ac3268cf27b7e8c7c5f00dea7a45d8e2fa113c913012f5144ef81db754f6df` | owns the interface (see engine_events.md) |

---

### `IVEngineClient::ClientCmd_Unrestricted` (slot 108)

- **Module:** `engine.dll` (the `VEngineClient015` object), called from `client.dll`.
- **Function:** puts a command line into the engine's command buffer without the
  `FCVAR_CLIENTCMD_CAN_EXECUTE` check, as if the player had typed it into the console. The
  command runs at the engine's own point in the frame.
- **Used by:** `src/engine/bridge/engine_bridge.cpp: EngineBridge::run_command`
  (`IVEngineClient::ClientCmd_Unrestricted`, `src/source_sdk/engine/engine_client.h`). `TestMode`
  (#26) reaches it through `Client::run_command` (`tests/in_game/scripted_test.cpp`), on both OSes.
- **Signature (Windows):** n/a, vtable slot 108 (`+0x1b0`) of the interface returned for
  `VEngineClient015`.
- **Signature (Linux):** n/a, slot 108 there too, from `client.so`'s own call (#61):
  [engine_events.md](engine_events.md#vengineclient015-slots-engineso).
- **Matches:** n/a.
- **How found:** the public Source SDK 2013 joystick code sends `"joyadvancedupdate silent\n"`
  through `ClientCmd_Unrestricted`. In the shipped `client.dll` the code that pushes that string, at
  `0x101535a0`, is `mov ecx, <engine client>; mov edx, [eax]; ...; push "joyadvancedupdate
  silent\n"; call [edx+0x1b0]`, so the function is slot `0x1b0 / 4 = 108`. The neighbouring
  slots were compared with the shifts recorded for `VEngineClient015` in
  [engine_events.md](engine_events.md): `ExecuteClientCmd` sits at 104 and `ClientCmd` at 7.
- **Why not the other two:** `ClientCmd` (slot 7) refused `map` in the game with
  "FCVAR_CLIENTCMD_CAN_EXECUTE prevented running command: map". `ExecuteClientCmd` (104) runs a
  command at once, inside the frame callback the test is stepped from; queuing it is the
  ordinary console path.
- **Evidence:** IDA (idalib) on a copy of `client.dll`: the string's one xref and the call's
  disassembly. In the game: `map sp_a1_intro3` from a test script loads the map.
- **Confidence:** observed. **Status:** verified in game on Windows and Linux. On Linux
  `tests/game/smoke.cfg` queued `map sp_a1_intro3` in the installed beta.16 build, saw
  `map_loaded` and `level_start`, and checked the map name and loading state (#2013).
