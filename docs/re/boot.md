# Boot screen: the engine's start-up stages and startup picture

Task #1226. Format: [README](README.md). Background: [renderer.md](renderer.md) (the device and
its Present hook), [loading_thread.md](loading_thread.md) (who may present while the game thread
is busy), [frontend.md](frontend.md) (the load hooks).

## Binaries

| OS | File | SHA-256 | Notes |
|---|---|---|---|
| Windows | `bin/tier0.dll` | `51cae0fcafb86b4a2794365d87dd1ac8936c928d9cd473127dfa8cdc4c98bf1b` | opened in REA (Ghidra 12.2) |
| Windows | `bin/engine.dll` | `a9c3aa414a063df575a8bc049dfcaf4841a7351089339f7d2c98ed75ef3d713f` | opened in REA (Ghidra 12.2) |

Copies in `research/rea/bin/` were opened; the game folder was only read. Linux: not checked
(no Linux binaries on the machine); the signatures are left empty there, so the boot screen
stays off on Linux and reports why (port issue linked from the PR).

---

## The start-up stages: `COM_TimestampedLog` (tier0)

`frontend/startup_stages.cpp`, signatures `startup_stage_export`, `startup_stage_log` and
`startup_stage_log_prologue` (`frontend/frontend_signatures.h`).

- **Windows:** export `COM_TimestampedLog` of `tier0.dll` (0x10004b10 in this build). The
  export is checked against `55 8B EC 81 EC ? ? 00 00 0F B6 05` before it is detoured; the
  detour copies the first 9 bytes (`push ebp; mov ebp, esp; sub esp, 0x41c`), which are position
  independent.
- **Linux:** not done (port issue).

**What it is.** A cdecl varargs function, `void COM_TimestampedLog( const char* format, ... )`.
REA's decompile shows it formats the message into a 1 KB stack buffer and, only while its own
switch byte (the one the prologue's `movzx` reads) is set, writes
it with a timestamp. Every module calls it at each start-up step and at each step of a map load,
always with a literal format string, so the format string names the stage.

**How it was found.** Its strings (`CModAppSystemGroup::Create() - Start`, `game->Init`,
`AttachToWindow`, `IGameSystem::PostInitAllSystems - Finish`, ...) are each referenced from one
call to the same tier0 import in engine.dll, client.dll and materialsystem.dll; REA resolved the
import to the export above.

**Evidence at runtime** (hidden test copy, Windows, `tests/game/smoke.cfg`): 638 calls in one
boot to the menu and one map load, all on the main thread. The detour forwards the varargs by
formatting them once into a 512-byte buffer and calling the original with `"%s"`, so the
engine's own log is unchanged.

Stages one boot logs, seconds from process start (the boot screen's bar table,
`features/loading/boot_screen.cpp`, is the share of the time to the first frame at each):

| Stage | s |
|---|---:|
| `CSourceAppSystemGroup::Create()` | 7.25 |
| `game->Init` | 8.58 |
| `SetMode - Finish` (device created) | 8.79 |
| `DrawStartupGraphic - Finish` | 8.89 |
| `CModAppSystemGroup::Create() - Finish` | 9.04 |
| `AttachToWindow` | 9.18 |
| `materials->CacheUsedMaterials()` | 9.25 |
| `g_pVGuiLocalize->AddFile` | 9.36 |
| `g_ClientDLL->Init` | 9.43 |
| `InitGameSystems - End` | 9.83 |
| `IGameSystem::PostInitAllSystems - Finish` | 10.06 |
| first frame | about 10.2 |

The device exists from `SetMode`, so the render hook now hooks Present as soon as the DXVK
device is found and the UI attaches then; the UI's window input is still attached only at the
first frame, after `AttachToWindow`, so the window chain keeps the order #1220 needs.

## The startup picture (engine, for part B)

- `CVideoMode_Common::SetupStartupGraphic` (0x101fc4a0 here) reads
  `materials/console/portal2_product_%d%s.vtf` (`%s` = `_widescreen` or empty),
  `materials/console/startup_loading.vtf` and `materials/vgui/portal2logo.vtf`, each through
  `g_pFullFileSystem`'s `IBaseFileSystem::ReadFile` (the +4 subobject's vtable slot 14), then
  unserializes them as VTF.
- The draw (0x101fc620) stretches the background over the whole back buffer and draws the logo
  centred at y = 390, 240 x 60 (scaled by height / 480; 380 and 300 x 75 with the gamepad UI).
  `startup_loading` is drawn only with `-debugstartupscreen`.

Evidence bundle: `boot-stages-tier0.json` (tier0 prologue bytes and decompile, the engine's
start-up picture functions), kept outside the repository; ask for it on the PR.
