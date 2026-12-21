# Bridges and funnels in a coop demo (#1499)

The recorded partner's carrier links (kind 10, [recorded-partner-plan.md](../recorded-partner-plan.md),
"Adaptive timing") need to know, tick by tick, which robot rode a light bridge or an excursion
funnel, and whether that bridge or funnel came out of a portal and whose. Everything here is
read from the demo's networked entity data (`src/features/demos/demo_carriers.*`, one walk of the
packets with `walk_entity_packets`). Nothing is hooked and no signature or offset is added, so
there is nothing OS-specific and no port issue. The live checks read two of the same fields on
the server by name (docs/re/entity_fields.md).

## Classes and props

Names from the demos' own send tables (Portal 2's, not in the public SDK). Handles in a demo
are 21 bits: the entity index is the low 11 bits (`handle_index_mask`), and `0x1fffff`
(index 2047) is an empty handle.

| Class | Prop | What it holds |
|---|---|---|
| `CPortal_Player` | `m_hGroundEntity` | what the robot stands on: a `CProjectedWallEntity` while on a bridge |
| `CPortal_Player` | `m_hTractorBeam` | the `CTrigger_TractorBeam` the robot is in; empty outside a funnel |
| `CPortal_Player` | `m_iEntityPortalledNetworkMessageCount` | goes up by one at each trip through a portal (kept in the robot track as `m_trips`) |
| `CProjectedWallEntity` | `m_hSourcePortal` | the portal this stretch of bridge comes out of; empty for the stretch from the emitter |
| `CProjectedWallEntity` | `m_hOwnerEntity` | the bridge projector (`CBaseProjector`, `prop_wall_projector`), the same for every stretch |
| `CProjectedWallEntity` | `m_vWorldSpace_WallMins`, `m_vWorldSpace_WallMaxs` | the stretch's box in the world (vectors). A bridge that isn't square to the world has a box bigger than it |
| `CProjectedTractorBeamEntity` | `m_hSourcePortal` | as for a bridge |
| `CProjectedTractorBeamEntity` | `m_hTractorBeamTrigger` | its `CTrigger_TractorBeam`, the handle a player's `m_hTractorBeam` holds |
| `CTrigger_TractorBeam` | `m_hOwnerEntity` | the funnel projector (`CPropTractorBeamProjector`) |
| `CProp_Portal` | `m_hFiredByPlayer` | who shot the portal: the owner a portal gate already carries |
| `CBaseProjector`, `CPropTractorBeamProjector` | `m_bEnabled` | on or off: the projector gates of kind 3 |

**A stretch after a portal is told from the emitter's** by `m_hSourcePortal`: the emitter's
stretch has an empty handle, and each stretch out of a portal names that portal's entity. A
bridge through two portals is three stretches (three entities), each with its own source; they
share `m_hOwnerEntity`. The portal's `m_hFiredByPlayer` (the portal gate's owner) then says
whose portal the robot's bridge or funnel came out of.

## Reading the uses

For each packet, for both robots in view: on a bridge when `m_hGroundEntity` is a
`CProjectedWallEntity`; else in a funnel when some `CProjectedTractorBeamEntity`'s
`m_hTractorBeamTrigger` is the robot's `m_hTractorBeam`. A use (`carrier_use_t`) runs from the
first packet to the first one where the kind, the stretch or its source changes. Each demo sees
both robots only while they are in its view, so the partner's demo gives its own uses and the
other demo of the run gives the runner's (`share_gates` → `take_carriers`).

## Reading the bridges' boxes (#1562)

The recorded partner's relations ([partner-body-plan.md](../partner-body-plan.md), Rule 5) also
need where each bridge is, for a robot that hits one without standing on it. `read_carriers`
gives every `CProjectedWallEntity` its stretches of ticks with the same box and source
(`bridge_box_t`), while the demo has it in view; the two demos' boxes are put together
(`share_gates`). The class also sends `m_flLength`, `m_flWidth`, `m_flHeight`, `m_vecOrigin` and
`m_angRotation`, which give a turned bridge's own box; nothing reads them yet.

## Evidence

Board world records (preview.portal2.sr, December 2026) and one full coop run's demos
(speedrun.com run `ydxppdqz`), read with the unit tests and scratch dumps of every prop of these
classes; none committed.

- **Wall Block, `111165` (orange) / `111166` (blue).** At tick 185 the projector's stretches
  1158 and 1160 have `m_hOwnerEntity` 36 and 42 (the two projectors) and an empty
  `m_hSourcePortal`. At 635 stretch 1174 (projector 36) gets `m_hSourcePortal` 256, orange's
  portal (`m_hFiredByPlayer` 2 since 539). Blue's `m_hGroundEntity` is 1174 at 647 and empty at
  650: blue rode orange's bridge from 647 (the plan's 650). Orange's on blue's bridge at 1060.
  The links found: a carrier hold `k` 649, `e` 928 (orange's pair closes), lag 279, a second
  hold at 1017, and a carrier wait at 1063.
- **Catapult 2** `84831` / `84830`: orange on blue's bridge at 714; blue on orange's at 1013,
  1065 and 1119. **Wall Intro** `158705` / `158704`: blue on orange's at 819, 866 and 1239, held
  from 819 to 1118. **Turret Walls** `106472` / `106471`: orange on blue's at 1165.
  **Catapult Wall Intro** `144537` / `144538`: each robot only on bridges out of its own
  portals, so no carrier link.
- **Boxes.** Cooperative Bridges, `158704` (orange) / `158705` (blue): orange's bridge out of
  its portal of 1189 has its underside where blue's head stops at 1212 (the gap between the two
  boxes goes from 10.6 units at 1211 to 0.0, and blue's upward speed from 880 to 0). Fling
  Block, `144537`: a flat box from (-97 -640 39) to (-33 272 39) for blue's bridge of 647, 64
  units wide, and (-447 -1958 -192) to (-389 -1929 400) for its bridge of 1087, which stands at
  an angle. The box has no thickness: a robot on it has its feet up to 8 units above in its
  guest's demo.
- **Funnels.** No board world record rides a funnel out of the other robot's portal; the full
  run does, on `mp_coop_tbeam_redirect`, `_drill`, `_laser_1`, `_polarity2`, `_polarity3` and
  `_end`. On `_polarity2` both demos have funnel 39 (projector 17) out of portal 940 from 646
  and 657, and the robot's `m_hTractorBeam` is that funnel's `m_hTractorBeamTrigger`. Funnel
  waits and holds are built from them (redirect `c` 972, laser 1 wait `c` 686 and hold `k` 918,
  polarity 2 `c` 657, end `c` 1088). `_catch_grind_1` and `_maze` have funnels, none through a
  portal.
- **Projectors switched by the runner.** None of these demos has a projector's `m_bEnabled`
  change during the run, so no kind 3 projector link was found in real data; the unit test
  `partner links carriers` covers it with a built demo.
- **Live.** The bridge hold reads the runner's `m_hGroundEntity` and that bridge's
  `m_hSourcePortal` on the server (handles, docs/re/entity_fields.md). Hidden game runs
  (Windows, December 2026): on `mp_coop_wall_5` `m_hGroundEntity` read 0 (the world) standing
  and -1 in the air; on `mp_coop_wall_block` (`tests/game/partner_links_carrier.cfg`) the
  emitter's stretches 1158 and 1160 read `m_hSourcePortal` -1 and stretch 1173 read 260, a
  portal; on `mp_coop_turret_walls` the clock read orange's ground 35 (a bridge) whose source,
  191, was blue's live portal, and freed that carrier hold. The
  player's `m_hTractorBeam` sits in the embedded `m_PortalLocal`. The field getter reads it as
  `m_PortalLocal.m_hTractorBeam` since #1548, but the clock doesn't ask yet, so a funnel hold
  isn't checked live: like every link the game can't read, it isn't waited for, and the
  console says why (`console_details`). Funnel waits are checked as portal waits (the runner's pair is there).
