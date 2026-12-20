# Lasers think every 3 ticks (#1529)

The recorded partner's laser phase ([recorded-partner-plan.md](../recorded-partner-plan.md),
"The partner's clock", step 4) needs to know when a laser traces its beam. No signature, offset
or hook is added: the clock reads `m_nNextThinkTick` by name (docs/re/entity_fields.md) and the
demos' `m_vEndPoint` (`src/features/demos/demo_lasers.*`). This note is the evidence for the
rule.

## StrikeThink

- **Module:** `server.dll` (Windows, sha256
  `012cfbc85e21797237a585d5e89050bf63f45a2cfee499587d3ce678266c84ad`), read with REA.
- **Function:** `CPortalLaser::StrikeThink`, at `0x103b6160` in that build. Found by its think
  name, the string `CPortalLaser::StrikeThink` at `0x1067ee98`, whose one code xref
  (`0x103b618f`) is in it.
- **What it does:** traces the beam and acts on what it hits, then calls `SetNextThink`
  (`0x100f8c30`, context 0) with `gpGlobals->curtime + portal_laser_normal_update`, or
  `portal_laser_high_precision_update` when the laser is in high precision mode.
- **The convars:** registered at `0x10572ffa`: `portal_laser_normal_update` default `"0.05"`
  (`0x1067f074`) and `portal_laser_high_precision_update` default `"0.03"` (`0x1067f0a0`). At
  60 ticks a second 0.05 s is 3 ticks: a laser's beam, and what it burns, moves only every third
  server tick, on a phase fixed by when the laser first thought.
- **Linux:** not checked. The client reads only a data-map field and demo props, both by name,
  so nothing here is OS-specific; if `server.so` differed in the update time, the phase rule
  would still read the real next think from `m_nNextThinkTick`.

## Seen in a demo and in our game

- Turret Ninja's WR, host demo (board 97171, packets every tick): `turretLaser_laser_2`'s
  reflected beam end changes at server ticks 1007, 1010 and 1013 only. The cube in orange's
  hands moves every tick in between.
- Our game (`mp_coop_paint_red_racer`, the clock's debug lines): the same laser's
  `m_nNextThinkTick` steps by 3 (635, 638, 641, …), and the turret flames start on those ticks.
- The outcome follows the phase: with the cube's path tick for tick the WR's, turret_2 lit and
  exploded only when the track tick played just before a think was the WR's (`T - 1` for a WR
  strike at `T`). Before the fix orange as the partner finished 1 run of 4, blue 2 of 3.
