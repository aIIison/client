#!/usr/bin/env pwsh
# The recorded partner on every coop challenge mode chamber with its world record
# demos, start to finish, on each side: one hidden game per map and side. Exits 1
# when a run failed.
#
#   pwsh tests/game/partner_full_runs.ps1 -Demos <folder of board_<id>.dem>
#   pwsh tests/game/partner_full_runs.ps1 -Maps mp_coop_wall_5 -Sides orange
#   pwsh tests/game/partner_full_runs.ps1 -Maps mp_coop_fling_3 -Sides orange -Late 120
#   pwsh tests/game/partner_full_runs.ps1 -Player all -Maps mp_coop_doors -PlayerDemos <folder of the other runs' board_<id>.dem>
#   pwsh tests/game/partner_full_runs.ps1 -Maps mp_coop_race_2 -Recover -Late 120
# -Debug and how a run is judged: see below.
param(
    # the folder with the board demos; P2SR_TEST_DEMOS by default.
    [string]$Demos = $env:P2SR_TEST_DEMOS,
    [string[]]$Maps = @(),
    [ValidateSet('orange', 'blue')][string[]]$Sides = @('orange', 'blue'),
    [string]$Out = '',
    # seconds of game time to let each run play past its timer's start, over the
    # map's own figure. with -RealTime seconds of real time: a hidden copy can
    # run slower than the game's time.
    [int]$Seconds = 0,
    # games at once, one map each; -RealTime runs go one by one.
    [int]$Jobs = 6,
    [string]$Build = '',
    [string]$Game = '',
    [ValidateSet('body', 'exact')][string]$Drive = 'body',
    [int]$Late = 0,
    [string[]]$Player = @(),
    # the folder with the other runs' demos; -Demos by default.
    [string]$PlayerDemos = '',
    [switch]$Recover,
    [switch]$RealTime,
    [switch]$Debug
)

# How a run is judged, and -Drive, -Late, -Player, -Recover, -RealTime and -Debug:
# The recorded partner on every coop challenge mode chamber, with its world record board demos,
# from start to finish, on each side: one hidden game per map and
# side through scripts/game_test.ps1, each with a user data folder of its own
# that holds the run's two demos in demo_cache (the board's own downloads).
# - partner orange: the test drive plays blue (player 0) from the WR's host
#   demo, the recorded partner orange from the guest's;
# - partner blue (You play: Orange): the test drive plays orange (player 1)
#   from the guest's demo, the partner blue from the host's.
# Partner timing Adaptive, the default; no cheats, and the player
# does nothing of its own:
# - -Drive body (the default): the driven player has a body too (
#   p2sr_test_drive_adaptive 1): it takes the next step of its run only where
#   the game lets it. Unlike the partner it can die, as a person can. The
#   record's pair must then match the recording: the run fails when the partner
#   stood at a link at all, the body of either stood (partner_body.h) longer
#   than 2 ticks or fell (was released, the Fell column) or the partner
#   finished more than outcome_late (6) ticks behind the WR (the Behind column);
# - -Drive exact: the driven player is placed on its run's own clock and never
#   waits; the same fails, but for its body;
# - -Late <ticks>: the driven player waits that long 30 ticks into the run, so
#   the player is late for everything by as much. The run fails when it
#   doesn't finish, the partner stood for good or an outcome was missed.
# With -Player the player is driven by someone else's slower run of the
# chamber and the partner still plays the record's: -Player <board demo id>[,<id>],
# or all, for the runs in $others below. Only the record's route has to work: a run is then
# - finished;
# - fell: the partner's body fell (reason@track tick), which ends the run, on any route: nobody comes
#   back from a fall. "test player: fell" is the driven player's own and doesn't count against it;
# - split: the run is on another route ($otherRoute below) and the partner stands
#   for something it needs that this run never gives it; the table says for what;
# - FAIL: anything else (no finish on the record's route, no stand, a crash). This and
#   fell count against the partner;
# - look: no finish, and it isn't settled whose fault that is ($unsure below).
# With -Recover, also together with -Late and -Player, the partner may go back in its run
# (p2sr_test_partner_recover 1, docs/recorded_partner.md, "Recoveries"). Nobody makes a mistake in these
# runs, so any going back fails the run. The Went back column counts each kind: after its own fall, for
# the player's next try, for a lost object, for its own work undone. A death that the partner's own run
# has isn't one. The run fails too when the log doesn't show that the recovery was on. With -Player a
# driven player that fell or died may send the partner back for their next try, from then on; it still fails for
# any other kind, and for one before that.
# A driven player that died and went on from its respawn fails a run of the record, with or without
# -Recover ("player died"), but not where its run died too: the Player column counts those apart.
# The run's time is counted from our timer's start. The Start column says when that wasn't the run's own tick: the
# map's timers are then ahead of the run or behind it, so a run that failed says so and is worth another game.
# The runs play one server tick a frame as fast as the computer draws
# (game_test.ps1 -Fast), about five times real time; -RealTime plays them at
# the game's own speed.
# The script exits 1 when a run failed. Each run waits the WR's time and some, then reads
# the game's console.log: the chamber's finish and time, the partner's
# outcomes (landed, done for it, missed and which), the teleports among its
# placements and how far it was each tick from where it was placed
# the tick before (its own movement is off, so that is what the game
# still moved it; portals it was placed into count apart), whether the game refused to place it, links it stood at for good,
# the ticks it stood before links it went on from, each stand of its body (reason ticks@track tick), each fall (reason@track tick) and each jump it took up again, and the same placement, stand and fall figures for the driven
# player. The table goes to the screen and to <Out>/table.md; each run's log
# stays in <Out>/<map>_<side>.log.
#
# Fast runs go six at once (-Jobs): each frame is one tick, so a busy computer
# can't change what happens in them. They still wait while the player's own
# game or a real-time test runs (scripts/lib/game_process.ps1).
# -Debug also keeps the game's portal events and inputs on portals
# (p2sr_debug_events) and lists the prop_portals a second in and at the
# end; at the end also both players' places and a picture of the player's
# view (<Out>/<map>_<side>.bmp), with the whole console log
# (<map>_<side>.console.log).

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/test_settings.ps1')
if (-not $Demos -or -not (Test-Path -LiteralPath $Demos)) {
    Write-Error 'no demo folder: pass -Demos or set P2SR_TEST_DEMOS' -ErrorAction Continue; exit 2
}

if (-not $PlayerDemos) { $PlayerDemos = $Demos }
if (-not $Out) {
    $Out = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-partner-runs-' + (Get-Date -Format 'yyyyMMdd-HHmmss'))
}

New-Item -ItemType Directory -Force -Path $Out | Out-Null

# each map's WR (preview.portal2.sr, rank 1 on 2026-12-20): the host's (blue) and the
# guest's (orange) board demo, and how long to let it play past its timer's start, in
# seconds: the WR's time and 25 for the partner's waits.
$runs = @(
    @{ Map = 'mp_coop_doors'; Name = 'Doors'; Blue = '184545'; Orange = '184544'; Seconds = 32 }
    @{ Map = 'mp_coop_race_2'; Name = 'Buttons'; Blue = '111781'; Orange = '111780'; Seconds = 43 }
    @{ Map = 'mp_coop_laser_2'; Name = 'Lasers'; Blue = '67590'; Orange = '67591'; Seconds = 44 }
    @{ Map = 'mp_coop_rat_maze'; Name = 'Rat Maze'; Blue = '185505'; Orange = '185504'; Seconds = 39 }
    @{ Map = 'mp_coop_laser_crusher'; Name = 'Laser Crusher'; Blue = '156180'; Orange = '156179'; Seconds = 35 }
    @{ Map = 'mp_coop_teambts'; Name = 'Behind the Scenes'; Blue = '84064'; Orange = '84065'; Seconds = 38 }
    @{ Map = 'mp_coop_fling_3'; Name = 'Flings'; Blue = '131849'; Orange = '131850'; Seconds = 38 }
    @{ Map = 'mp_coop_infinifling_train'; Name = 'Infinifling'; Blue = '160256'; Orange = '160257'; Seconds = 36 }
    @{ Map = 'mp_coop_come_along'; Name = 'Team Retrieval'; Blue = '126674'; Orange = '126673'; Seconds = 40 }
    @{ Map = 'mp_coop_fling_1'; Name = 'Vertical Flings'; Blue = '95163'; Orange = '95164'; Seconds = 39 }
    @{ Map = 'mp_coop_catapult_1'; Name = 'Catapults'; Blue = '174733'; Orange = '174734'; Seconds = 37 }
    @{ Map = 'mp_coop_multifling_1'; Name = 'Multifling'; Blue = '139389'; Orange = '139388'; Seconds = 49 }
    @{ Map = 'mp_coop_fling_crushers'; Name = 'Fling Crushers'; Blue = '124195'; Orange = '124194'; Seconds = 39 }
    @{ Map = 'mp_coop_fan'; Name = 'Industrial Fan'; Blue = '159484'; Orange = '159483'; Seconds = 44 }
    @{ Map = 'mp_coop_wall_intro'; Name = 'Cooperative Bridges'; Blue = '158705'; Orange = '158704'; Seconds = 48 }
    @{ Map = 'mp_coop_wall_2'; Name = 'Bridge Swap'; Blue = '58948'; Orange = '58947'; Seconds = 35 }
    @{ Map = 'mp_coop_catapult_wall_intro'; Name = 'Fling Block'; Blue = '144537'; Orange = '144538'; Seconds = 39 }
    @{ Map = 'mp_coop_wall_block'; Name = 'Catapult Block'; Blue = '111166'; Orange = '111165'; Seconds = 41 }
    @{ Map = 'mp_coop_catapult_2'; Name = 'Bridge Fling'; Blue = '84830'; Orange = '84831'; Seconds = 43 }
    @{ Map = 'mp_coop_turret_walls'; Name = 'Turret Walls'; Blue = '106471'; Orange = '106472'; Seconds = 45 }
    @{ Map = 'mp_coop_turret_ball'; Name = 'Turret Assassin'; Blue = '111201'; Orange = '111200'; Seconds = 43 }
    @{ Map = 'mp_coop_wall_5'; Name = 'Bridge Testing'; Blue = '129454'; Orange = '129453'; Seconds = 59 }
    @{ Map = 'mp_coop_tbeam_redirect'; Name = 'Cooperative Funnels'; Blue = '158095'; Orange = '158096'; Seconds = 37 }
    @{ Map = 'mp_coop_tbeam_drill'; Name = 'Funnel Drill'; Blue = '109592'; Orange = '109591'; Seconds = 41 }
    @{ Map = 'mp_coop_tbeam_catch_grind_1'; Name = 'Funnel Catch'; Blue = '143921'; Orange = '143923'; Seconds = 35 }
    @{ Map = 'mp_coop_tbeam_laser_1'; Name = 'Funnel Laser'; Blue = '111799'; Orange = '111800'; Seconds = 37 }
    @{ Map = 'mp_coop_tbeam_polarity'; Name = 'Cooperative Polarity'; Blue = '85113'; Orange = '85112'; Seconds = 33 }
    @{ Map = 'mp_coop_tbeam_polarity2'; Name = 'Funnel Hop'; Blue = '145642'; Orange = '145643'; Seconds = 37 }
    @{ Map = 'mp_coop_tbeam_polarity3'; Name = 'Advanced Polarity'; Blue = '160008'; Orange = '160009'; Seconds = 36 }
    @{ Map = 'mp_coop_tbeam_maze'; Name = 'Funnel Maze'; Blue = '158499'; Orange = '158500'; Seconds = 40 }
    @{ Map = 'mp_coop_tbeam_end'; Name = 'Turret Warehouse'; Blue = '184368'; Orange = '184367'; Seconds = 47 }
    @{ Map = 'mp_coop_paint_come_along'; Name = 'Repulsion Jumps'; Blue = '127362'; Orange = '127363'; Seconds = 34 }
    @{ Map = 'mp_coop_paint_redirect'; Name = 'Double Bounce'; Blue = '109520'; Orange = '109519'; Seconds = 36 }
    @{ Map = 'mp_coop_paint_bridge'; Name = 'Bridge Repulsion'; Blue = '63892'; Orange = '63893'; Seconds = 38 }
    @{ Map = 'mp_coop_paint_walljumps'; Name = 'Wall Repulsion'; Blue = '85066'; Orange = '85067'; Seconds = 43 }
    @{
        Map = 'mp_coop_paint_speed_fling'
        Name = 'Propulsion Crushers'
        Blue = '144628'
        Orange = '144627'
        Seconds = 45
    }
    @{ Map = 'mp_coop_paint_red_racer'; Name = 'Turret Ninja'; Blue = '97171'; Orange = '97172'; Seconds = 39 }
    @{
        Map = 'mp_coop_paint_speed_catch'
        Name = 'Propulsion Retrieval'
        Blue = '151101'
        Orange = '151102'
        Seconds = 40
    }
    @{ Map = 'mp_coop_paint_longjump_intro'; Name = 'Vault Entrance'; Blue = '175094'; Orange = '175095'; Seconds = 54 }
    @{ Map = 'mp_coop_separation_1'; Name = 'Separation'; Blue = '144261'; Orange = '144260'; Seconds = 54 }
    @{ Map = 'mp_coop_tripleaxis'; Name = 'Triple Axis'; Blue = '96211'; Orange = '96212'; Seconds = 45 }
    @{ Map = 'mp_coop_catapult_catch'; Name = 'Catapult Catch'; Blue = '56453'; Orange = '56452'; Seconds = 34 }
    @{ Map = 'mp_coop_2paints_1bridge'; Name = 'Bridge Gels'; Blue = '139238'; Orange = '139239'; Seconds = 47 }
    @{ Map = 'mp_coop_paint_conversion'; Name = 'Maintenance'; Blue = '171525'; Orange = '171526'; Seconds = 64 }
    @{ Map = 'mp_coop_bridge_catch'; Name = 'Bridge Catch'; Blue = '89245'; Orange = '89246'; Seconds = 45 }
    @{ Map = 'mp_coop_laser_tbeam'; Name = 'Double Lift'; Blue = '187335'; Orange = '187336'; Seconds = 36 }
    @{ Map = 'mp_coop_paint_rat_maze'; Name = 'Gel Maze'; Blue = '183767'; Orange = '183768'; Seconds = 45 }
    @{ Map = 'mp_coop_paint_crazy_box'; Name = 'Crazier Box'; Blue = '145511'; Orange = '145512'; Seconds = 49 }
)

# other people's runs of the map for -Player, at about 1.2 and 1.5 times the
# record's time, not by its players, whose recording stops with the run
# (preview.portal2.sr on 2026-12-21, read with read_replay): the
# demo of the robot to drive, and the run's time in ticks. the demos are the
# board's /api/v1/demos/<id>/file, saved as board_<id>.dem.
$others = @{
    mp_coop_doors = @{ Blue = @{ '108369' = 445; '151298' = 560 }; Orange = @{ '108370' = 445; '120229' = 575 } }
    mp_coop_race_2 = @{ Blue = @{ '186322' = 1264; '143144' = 1578 }; Orange = @{ '57746' = 1267; '104898' = 1573 } }
    mp_coop_laser_2 = @{ Blue = @{ '53300' = 1314; '84637' = 1646 }; Orange = @{ '53301' = 1314; '157524' = 1642 } }
    mp_coop_rat_maze = @{ Blue = @{ '27688' = 1001; '128016' = 1240 }; Orange = @{ '91713' = 1002; '128017' = 1240 } }
    mp_coop_laser_crusher = @{ Blue = @{ '173664' = 679; '146044' = 849 }; Orange = @{ '47923' = 677; '149746' = 845 } }
    mp_coop_teambts = @{ Blue = @{ '29209' = 897; '81812' = 1114 }; Orange = @{ '84165' = 896; '129778' = 1117 } }
    mp_coop_fling_3 = @{ Blue = @{ '171552' = 935; '147154' = 1168 }; Orange = @{ '173807' = 943; '147155' = 1168 } }
    mp_coop_infinifling_train = @{
        Blue = @{ '113913' = 755; '77561' = 944 }; Orange = @{ '138798' = 755; '173674' = 949 }
    }
    mp_coop_come_along = @{
        Blue = @{ '103181' = 1074; '128893' = 1339 }; Orange = @{ '29649' = 1074; '140006' = 1352 }
    }
    mp_coop_fling_1 = @{ Blue = @{ '76169' = 992; '149847' = 1236 }; Orange = @{ '53889' = 988; '70544' = 1248 } }
    mp_coop_catapult_1 = @{ Blue = @{ '161574' = 812; '125292' = 1003 }; Orange = @{ '160946' = 823; '162187' = 1018 } }
    mp_coop_multifling_1 = @{
        Blue = @{ '124629' = 1698; '65041' = 2137 }; Orange = @{ '30325' = 1698; '185621' = 2132 }
    }
    mp_coop_fling_crushers = @{
        Blue = @{ '79737' = 990; '86458' = 1232 }; Orange = @{ '175594' = 989; '65570' = 1236 }
    }
    mp_coop_fan = @{ Blue = @{ '137098' = 1348; '107414' = 1670 }; Orange = @{ '158874' = 1347; '47049' = 1597 } }
    mp_coop_wall_intro = @{
        Blue = @{ '156952' = 1609; '48704' = 2015 }; Orange = @{ '163913' = 1633; '171283' = 2015 }
    }
    mp_coop_wall_2 = @{ Blue = @{ '161141' = 707; '131120' = 880 }; Orange = @{ '161980' = 707; '125302' = 881 } }
    mp_coop_catapult_wall_intro = @{
        Blue = @{ '64265' = 998; '96474' = 1242 }; Orange = @{ '30735' = 995; '163462' = 1243 }
    }
    mp_coop_wall_block = @{
        Blue = @{ '77688' = 1142; '139328' = 1422 }; Orange = @{ '104597' = 1145; '101150' = 1442 }
    }
    mp_coop_catapult_2 = @{
        Blue = @{ '111752' = 1265; '157429' = 1579 }; Orange = @{ '163039' = 1266; '150171' = 1583 }
    }
    mp_coop_turret_walls = @{
        Blue = @{ '68709' = 1406; '152082' = 1775 }; Orange = @{ '150094' = 1416; '81520' = 1758 }
    }
    mp_coop_turret_ball = @{ Blue = @{ '61631' = 1255; '77566' = 1575 }; Orange = @{ '27233' = 1252; '35524' = 1540 } }
    mp_coop_wall_5 = @{ Blue = @{ '51375' = 2385; '150221' = 2953 }; Orange = @{ '85168' = 2399; '150220' = 2953 } }
    mp_coop_tbeam_redirect = @{
        Blue = @{ '80014' = 856; '42498' = 1048 }; Orange = @{ '159069' = 849; '113983' = 1044 }
    }
    mp_coop_tbeam_drill = @{ Blue = @{ '41046' = 1123; '82800' = 1377 }; Orange = @{ '150276' = 1128; '89964' = 1406 } }
    mp_coop_tbeam_catch_grind_1 = @{
        Blue = @{ '62452' = 675; '96094' = 831 }; Orange = @{ '62451' = 675; '96093' = 831 }
    }
    mp_coop_tbeam_laser_1 = @{
        Blue = @{ '34993' = 856; '104664' = 1061 }; Orange = @{ '138377' = 865; '104663' = 1061 }
    }
    mp_coop_tbeam_polarity = @{
        Blue = @{ '155587' = 569; '145190' = 701 }; Orange = @{ '67798' = 570; '173707' = 666 }
    }
    mp_coop_tbeam_polarity2 = @{
        Blue = @{ '44792' = 852; '173708' = 1083 }; Orange = @{ '75935' = 855; '173709' = 1083 }
    }
    mp_coop_tbeam_polarity3 = @{
        Blue = @{ '45678' = 757; '174426' = 982 }; Orange = @{ '132060' = 759; '142289' = 986 }
    }
    mp_coop_tbeam_maze = @{ Blue = @{ '38246' = 1017; '147593' = 1267 }; Orange = @{ '160993' = 964; '147594' = 1267 } }
    mp_coop_tbeam_end = @{ Blue = @{ '35078' = 1542; '76541' = 1901 }; Orange = @{ '36689' = 1558; '51894' = 1908 } }
    mp_coop_paint_come_along = @{
        Blue = @{ '122712' = 647; '40199' = 793 }; Orange = @{ '30369' = 614; '171466' = 826 }
    }
    mp_coop_paint_redirect = @{
        Blue = @{ '159766' = 740; '155596' = 914 }; Orange = @{ '85838' = 743; '108529' = 925 }
    }
    mp_coop_paint_bridge = @{ Blue = @{ '84604' = 926; '163823' = 1157 }; Orange = @{ '84603' = 926; '119835' = 1145 } }
    mp_coop_paint_walljumps = @{
        Blue = @{ '149398' = 1268; '151356' = 1530 }; Orange = @{ '110003' = 1273; '129984' = 1569 }
    }
    mp_coop_paint_speed_fling = @{
        Blue = @{ '139159' = 1419; '85096' = 1725 }; Orange = @{ '45515' = 1384; '85095' = 1725 }
    }
    mp_coop_paint_red_racer = @{
        Blue = @{ '137737' = 956; '187192' = 1193 }; Orange = @{ '118646' = 945; '58355' = 1187 }
    }
    mp_coop_paint_speed_catch = @{
        Blue = @{ '87073' = 1074; '86445' = 1355 }; Orange = @{ '87072' = 1074; '129604' = 1338 }
    }
    mp_coop_paint_longjump_intro = @{
        Blue = @{ '138681' = 2072; '173721' = 2559 }; Orange = @{ '139691' = 2072; '173720' = 2559 }
    }
    mp_coop_separation_1 = @{
        Blue = @{ '43362' = 2053; '127544' = 2505 }; Orange = @{ '186756' = 2075; '127545' = 2505 }
    }
    mp_coop_tripleaxis = @{ Blue = @{ '182496' = 1449; '54885' = 1797 }; Orange = @{ '162806' = 1432; '54886' = 1797 } }
    mp_coop_catapult_catch = @{
        Blue = @{ '86960' = 584; '104282' = 757 }; Orange = @{ '165452' = 583; '186757' = 734 }
    }
    mp_coop_2paints_1bridge = @{
        Blue = @{ '47354' = 1559; '81870' = 1931 }; Orange = @{ '162162' = 1656; '114384' = 1938 }
    }
    mp_coop_paint_conversion = @{
        Blue = @{ '36472' = 2777; '42222' = 3420 }; Orange = @{ '108475' = 2786; '64224' = 3479 }
    }
    mp_coop_bridge_catch = @{
        Blue = @{ '156594' = 1390; '82129' = 1713 }; Orange = @{ '40649' = 1380; '72797' = 1623 }
    }
    mp_coop_laser_tbeam = @{ Blue = @{ '187708' = 769; '32079' = 951 }; Orange = @{ '187707' = 769; '32080' = 951 } }
    mp_coop_paint_rat_maze = @{
        Blue = @{ '40598' = 1419; '183687' = 1750 }; Orange = @{ '40599' = 1419; '42408' = 1789 }
    }
    mp_coop_paint_crazy_box = @{
        Blue = @{ '168135' = 1713; '64881' = 2132 }; Orange = @{ '187522' = 1671; '86764' = 2150 }
    }
}

# -File passes a list as one string (-Maps a,b).
$Maps = @($Maps | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
if ($Maps.Count -gt 0) { $runs = @($runs | Where-Object { $Maps -contains $_.Map -or $Maps -contains $_.Name }) }

$Player = @($Player | ForEach-Object { $_ -split ',' } | Where-Object { $_ })

# those on another route than the record's: a portal, bridge or funnel one robot needs of
# the other is never there in the other half, or the robots do each other's part.
$otherRoute = -split @'
27688 32079 32080 36472 40199 42222 42498 48704 53889 57746 58355 64224 64881 65041 65570 68709
72797 79737 81520 81870 82129 82800 84603 84604 84637 85168 86458 86764 89964 91713 101150 104898
108475 110003 111752 113983 114384 118646 119835 124629 125302 128016 128017 128893 129604 129778
129984 131120 132060 137737 139328 139691 143144 147154 147155 149398 149847 150094 150171 150221
151356 152082 156594 156952 157429 157524 162162 162187 162806 163823 163913 171283 173720 175594
185621 186322 187192 187522 187707 187708
'@

# the same jobs, but one portal on another surface or far off: read the two demos before one that
# doesn't finish is called another route. And three the driven player can't play: the cube in its
# hands ends elsewhere than in its demo (53301, 147594), its floor is a swinging panel (53300).
$unsure = -split @'
40598 40599 42408 45515 53300 53301 85095 85096 104663 104664 108369 108370 120229 139159 147594
151298 183687
'@

# the games of a map: one a side, or one for each of -Player's runs of it.
function Get-Games($run) {
    foreach ($side in $Sides) {
        if (-not $Player) { @{ Side = $side }; continue }
        $runsOf = $others[$run.Map][$(if ($side -eq 'orange') { 'Blue' } else { 'Orange' })]
        $runsOf.GetEnumerator() |
            Where-Object { $Player -contains 'all' -or $Player -contains $_.Key } |
            Sort-Object Value |
            ForEach-Object { @{ Side = $side; Id = $_.Key; Ticks = $_.Value } }
    }
}

# an id is checked against the whole table: with -Jobs each map's copy is given all of them.
$known = @($others.Values | ForEach-Object { $_.Blue.Keys; $_.Orange.Keys })
$unknown = @($Player | Where-Object { $_ -ne 'all' -and $known -notcontains $_ })
if ($unknown.Count) { Write-Error "no such run in `$others: $($unknown -join ', ')" -ErrorAction Continue; exit 2 }
$runs = @($runs | Where-Object { @(Get-Games $_).Count })
if (-not $runs.Count) { Write-Error 'no run for these maps and sides' -ErrorAction Continue; exit 2 }

# several games at once: this script again, once a map, and their tables put together.
if ($Jobs -gt 1 -and $runs.Count -gt 1 -and -not $RealTime) {
    $pass = @(foreach ($name in $PSBoundParameters.Keys) {
        $value = $PSBoundParameters[$name]
        if ($name -in 'Jobs', 'Maps', 'Out') { continue }
        if ($value -is [switch]) { if ($value) { "-$name" } } else { "-$name"; '"' + ($value -join ',') + '"' }
    })
    $shell = (Get-Process -Id $PID).Path
    $started = @()
    foreach ($run in $runs) {
        while (@($started | Where-Object { -not $_.HasExited }).Count -ge $Jobs) { Start-Sleep -Milliseconds 300 }
        $arguments = @(
            '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$PSCommandPath`"", '-Maps', $run.Map, '-Out',
                "`"$(Join-Path $Out $run.Map)`""
        ) + $pass
        $process = Start-Process -FilePath $shell -ArgumentList $arguments -PassThru -WindowStyle Hidden
        $null = $process.Handle  # or ExitCode stays empty
        $started += $process
    }
    $started | Wait-Process
    $table = @()
    foreach ($run in $runs) {
        $part = Join-Path $Out "$($run.Map)/table.md"
        if (-not (Test-Path -LiteralPath $part)) { Write-Warning "$($run.Name): no table"; continue }
        $lines = @(Get-Content -LiteralPath $part -Encoding UTF8)
        $table += if ($table.Count) { $lines | Select-Object -Skip 2 } else { $lines }
        Get-ChildItem -LiteralPath (Join-Path $Out $run.Map) -File |
            Where-Object Name -NE 'table.md' |
            Move-Item -Destination $Out -Force
        Remove-Item -LiteralPath (Join-Path $Out $run.Map) -Recurse -Force
    }
    $table | Set-Content -LiteralPath (Join-Path $Out 'table.md') -Encoding UTF8
    $table | ForEach-Object { Write-Host $_ }
    exit [int](@($started | Where-Object { $_.ExitCode -ne 0 }).Count -gt 0)
}

function Get-All([string[]]$lines, [string]$pattern) {
    return , @($lines | ForEach-Object { [regex]::Match($_, $pattern) } | Where-Object Success)
}

# what a player's body (partner_body.h) did: its stands (reason ticks@track tick), the longest one's
# ticks, its falls (reason@track tick), and why it still stands ('' when it doesn't).
function Get-Body([string[]]$lines, [string]$who) {
    $stood = Get-All $lines "${who}: its body (?:goes on|still stands) (?:from|at) track tick (\d+) after (\d+) ticks \((\w+)\)"
    $fell = Get-All $lines "${who}: its body is released at track tick (\d+) \(server tick \d+\): (\w+)"
    $tookUp = Get-All $lines "${who}: its body takes its jump up again at track tick (\d+)"
    $now = Get-All $lines "${who}: its body (?:(goes on)|stands) (?:from|at) track tick \d+ .*?(\w+)\)?$"
    return @{
        Stood   = if ($stood.Count) {
            ($stood | ForEach-Object { "$($_.Groups[3].Value) $($_.Groups[2].Value)@$($_.Groups[1].Value)" }) -join ', '
        } else {
            '0'
        }
        Longest = ($stood | ForEach-Object { [int]$_.Groups[2].Value } | Measure-Object -Maximum).Maximum + 0
        Fell    = if ($fell.Count) {
            (
                ($fell | ForEach-Object { "$($_.Groups[2].Value)@$($_.Groups[1].Value)" }) -join ', '
            ) + $(
                if ($tookUp.Count) { "; up again @$(($tookUp | ForEach-Object { $_.Groups[1].Value }) -join ', @')" }
            )
        } else {
            '0'
        }
        Now     = if ($now.Count -and -not $now[-1].Groups[1].Success) { $now[-1].Groups[2].Value } else { '' }
    }
}

# how often the partner went back in its run, by kind: 'fall 1, next try 2', '0' for never. each kind has a line
# as it sets off; one that went back without such a line is 'other'.
function Get-WentBack([string[]]$lines) {
    $who = '^\[p2sr\] recorded_partner: '
    $kinds = [ordered]@{
        'fall'        = 'gets up after its fall at track tick'
        'next try'    = "goes back for the runner's next try"
        'lost object' = "goes back for its lost object's pickup"
        'work undone' = 'goes back for its own work that is gone'
    }
    $said = 0
    $counts = @(
        foreach ($kind in $kinds.Keys) {
            $count = (Get-All $lines ($who + $kinds[$kind])).Count
            $said += $count
            if ($count) { "$kind $count" }
        }
    )
    $other = (Get-All $lines ($who + 'goes back from track tick')).Count - $said
    if ($other -gt 0) { $counts += "other $other" }
    return $(if ($counts.Count) { $counts -join ', ' } else { '0' })
}

# how often it went back for the player's next try once the driven player had fallen or died: that is theirs, and any
# other going back isn't.
function Get-PlayersTries([string[]]$lines) {
    $down = $false
    $count = 0
    foreach ($line in $lines) {
        if ($line -match 'test_drive: (its body is released at track tick|player \d stands on its run again)') { $down = $true }
        if ($down -and $line -match "^\[p2sr\] recorded_partner: goes back for the runner's next try") { $count++ }
    }
    return $count
}

# how our timer's last start lies to the run's, in ticks: 'on its tick', '1403 late', '100 early', 'before the demos
# were read' when the partner didn't know the run's yet, '?' for none.
function Get-Start([string[]]$lines) {
    $starts = Get-All $lines '^\[p2sr\] recorded_partner: our timer started at server tick (\d+), the run''s at (-?\d+)'
    if (-not $starts.Count) { return '?' }
    if ([int]$starts[-1].Groups[2].Value -lt 0) { return 'before the demos were read' }
    $late = [int]$starts[-1].Groups[1].Value - [int]$starts[-1].Groups[2].Value
    if (-not $late) { return 'on its tick' }
    return "$([math]::Abs($late)) $(if ($late -gt 0) { 'late' } else { 'early' })"
}

# a time as the finish line writes it (1:02.35 or 6.23) in ticks.
function ConvertTo-Ticks([string]$time) {
    $parts = $time.Split(':')
    $seconds = [double]::Parse($parts[-1], [Globalization.CultureInfo]::InvariantCulture)
    if ($parts.Count -gt 1) { $seconds += 60 * [int]$parts[0] }
    return [int][math]::Round($seconds * 60)
}

# how a game against another run ended. $stand is the link the partner stands at
# for good ('gate wait @exit_door'), '' for none; its body's reason comes before it.
function Get-Verdict([string[]]$lines, [bool]$finished, [bool]$ended, [string]$stand, [string]$route) {
    # a robot that falls and doesn't take its jump up again stays down until the player resets,
    # so the first such fall before the finish ends the run.
    $down = [ordered]@{}
    foreach ($line in $lines) {
        if ($line -match 'run finished: ') { break }
        if ($line -match '(recorded_partner|test_drive): its body takes its jump up again') {
            $down.Remove($Matches[1])
        }
        if (
            $line -match '(recorded_partner|test_drive): its body is released at track tick (\d+) \(server tick \d+\): (\w+)'
        ) {
            $down[$Matches[1]] = "$(if ($Matches[1] -eq 'test_drive') { 'test player: ' })fell $($Matches[3])@$($Matches[2])"
        }
    }
    if ($down.Count) { return @($down.Values)[0] }
    if ($finished) { return 'finished' }
    if (-not $ended) { return 'FAIL: the game ended early' }
    $body = Get-Body $lines 'recorded_partner'
    $why = @($body.Now, $stand | Where-Object { $_ }) -join ', '
    if (-not $why) { return 'FAIL: no finish, and it stands for nothing' }
    if ($route -eq 'other') { return "split: $why" }
    $player = Get-Body $lines 'test_drive'
    $does = if ($player.Now) {
        "'s body stands for $($player.Now)"
    } elseif ((Get-All $lines "test_drive: player \d's run has ended").Count) {
        "'s run at its end"
    } else {
        "'s run not at its end"
    }
    return "$(if ($route -eq 'unsure') { 'look' } else { 'FAIL' }): stands for $why, the player$does"
}

$stands = 'recorded_partner: its body stands at track tick 5 (server tick 6): portals'
$falls = 'recorded_partner: its body is released at track tick 7 (server tick 8): bridge'
$goesOn = 'recorded_partner: its body goes on from track tick 5 after 3 ticks (portals)'
foreach ($case in @(
        @('finished', @(), $true, $true, '', 'record'),
        @('FAIL: the game ended early', @($stands), $false, $false, '', 'other'),
        @('FAIL: no finish, and it stands for nothing', @($stands, $goesOn), $false, $true, '', 'other'),
        @('split: portals', @($stands), $false, $true, '', 'other'),
        @('split: portals, gate wait a', @($stands), $false, $true, 'gate wait a', 'other'),
        @('fell bridge@7', @($falls, 'run finished: Doors 9.00, x'), $true, $true, '', 'other'),
        @('finished', @('run finished: Doors 9.00, x', $falls), $true, $true, '', 'record'),
        @(
            'finished', @(
                $falls, 'recorded_partner: its body takes its jump up again at track tick 9 (server tick 11)',
                    'run finished: Doors 9.00, x'
            ), $true, $true, '', 'record'
        ),
        @(
            'test player: fell bridge@7', @(
                ($falls -replace 'recorded_partner', 'test_drive'), $falls
            ), $false, $true, '', 'record'
        ),
        @(
            "FAIL: stands for portals, the player's run at its end", @(
                $stands, "test_drive: player 0's run has ended at 1 2 3"
            ), $false, $true, '', 'record'
        ),
        @(
            "FAIL: stands for gate wait a, the player's body stands for door", @(
                'test_drive: its body stands at track tick 5 (server tick 6): door'
            ), $false, $true, 'gate wait a', 'record'
        ),
        @("look: stands for portals, the player's run not at its end", @($stands), $false, $true, '', 'unsure'))) {
    $got = Get-Verdict $case[1] $case[2] $case[3] $case[4] $case[5]
    if ($got -ne $case[0]) { throw "Get-Verdict: '$got' where '$($case[0])' was expected" }
}

$partner = '[p2sr] recorded_partner: '
$back = "${partner}goes back from track tick 9 to 5 (server tick 20)"
foreach ($case in @(
        @('0', @("${partner}the ground to walk back over: 9 places", "${partner}goes on from track tick 5 after 3 ticks standing")),
        @('fall 1', @("${partner}gets up after its fall at track tick 9, for track tick 5 (server tick 11), 0 tries before it", $back)),
        @('lost object 1', @("${partner}goes back for its lost object's pickup at run tick 7, from track tick 9 for track tick 5")),
        @(
            'next try 2, work undone 1, other 1', @(
                "${partner}goes back for the runner's next try with its portals at run tick 7, from track tick 9", $back,
                "${partner}goes back for the runner's next try with its portals at run tick 7, from track tick 9", $back,
                "${partner}goes back for its own work that is gone at run tick 7, from track tick 9", $back, $back
            )
        ))) {
    $got = Get-WentBack $case[1]
    if ($got -ne $case[0]) { throw "Get-WentBack: '$got' where '$($case[0])' was expected" }
}

$died = "[p2sr] test_drive: player 1 stands on its run again, at run tick 271"
$fallen = '[p2sr] test_drive: its body is released at track tick 7 (server tick 8): bridge'
$again = "${partner}goes back for the runner's next try with its portals at run tick 7, from track tick 9"
$undone = "${partner}goes back for its own work that is gone, at run tick 7, from track tick 9"
foreach ($case in @(
        @(0, @($again, $died)),
        @(0, @($undone, $died, $undone)),
        @(1, @($again, $died, $again, $back)),
        @(2, @($fallen, '[p2sr] test_drive: its body takes its jump up again at track tick 9', $again, $back, $again)))) {
    $got = Get-PlayersTries $case[1]
    if ($got -ne $case[0]) { throw "Get-PlayersTries: $got where $($case[0]) was expected" }
}

$timer = "${partner}our timer started at server tick"
foreach ($case in @(
        @('?', @()),
        @('on its tick', @("$timer 95, the run's at -1", "$timer 340, the run's at 340")),
        @('1403 late', @("$timer 1743, the run's at 340")),
        @('before the demos were read', @("$timer 95, the run's at -1", "$timer 108, the run's at -1")))) {
    $got = Get-Start $case[1]
    if ($got -ne $case[0]) { throw "Get-Start: '$got' where '$($case[0])' was expected" }
}

$rows = @()
foreach ($run in $runs) {
    foreach ($one in @(Get-Games $run)) {
        $side = $one.Side
        $label = "$($run.Map)_$side$(if ($one.Id) { "_$($one.Id)" })"
        $data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-data-' + [guid]::NewGuid().ToString('N'))
        New-Item -ItemType Directory -Force -Path (Join-Path $data 'demo_cache') | Out-Null
        foreach ($id in @($run.Blue, $run.Orange)) {
            Copy-Item -LiteralPath (Join-Path $Demos "board_$id.dem") -Destination (Join-Path $data 'demo_cache')
        }
        if ($one.Id) {
            Copy-Item -LiteralPath (
                Join-Path $PlayerDemos "board_$($one.Id).dem"
            ) -Destination (
                Join-Path $data 'demo_cache'
            )
        }
        Write-TestSettings $data "recorded_partner_robot = `"$side`"`n"

        # the driven player is the other robot, from its own half of the run,
        # or from another run, whose time tells where that starts.
        $slot = if ($side -eq 'orange') { 0 } else { 1 }

        # like the partner it reads both of the run's demos.
        $pair = if ($slot -eq 0) { $run.Blue, $run.Orange } else { $run.Orange, $run.Blue }
        $driven = "$slot demo_cache/board_$($pair[0]).dem 0 demo_cache/board_$($pair[1]).dem"
        if ($one.Id) { $driven = "$slot demo_cache/board_$($one.Id).dem $($one.Ticks)" }
        $recoverOn = if ($Recover) { 'p2sr_test_partner_recover 1' } else { '' }
        $hold = if ($Late -gt 0) { "p2sr_test_drive_hold $slot 30 $Late" } else { '' }
        $seconds = $(
            if ($Seconds -gt 0) {
                $Seconds
            } elseif ($one.Id) {
                25 + [math]::Ceiling($one.Ticks / 60)
            } else {
                $run.Seconds
            }
        ) + [math]::Ceiling(
            $Late / 60
        )
        $script = Join-Path $data 'partner_full_run.cfg'
        $debugOn = if ($Debug) { 'p2sr_debug_events 1' } else { '' }
        $portals = if ($Debug) {
            'cmd1 script {::p2sr_l<-function(p){if(p)printl("[p2sr] test: prop_portal "+p.entindex()+" at "+p.GetOrigin().ToKVString()+" facing "+p.GetAngles().ToKVString()+" team "+p.GetTeam()+" owner "+p.GetOwner())||::p2sr_l(Entities.FindByClassname(p,"prop_portal"))}} {p2sr_l(Entities.FindByClassname(null,"prop_portal"))}'+"`n"+'cmd1 script {::p2sr_g<-function(p){if(p)printl("[p2sr] test: weapon_portalgun "+p.entindex()+" owner "+p.GetOwner()+" parent "+p.GetMoveParent())||::p2sr_g(Entities.FindByClassname(p,"weapon_portalgun"))}} {p2sr_g(Entities.FindByClassname(null,"weapon_portalgun"))}'
        } else {
            ''
        }
        [IO.File]::WriteAllText($script, @"
+p2sr_hold console_details
p2sr_wait 30
engine_no_focus_sleep 0
fps_max 0
p2sr_test_drive_adaptive $(if ($Drive -eq 'body') { 1 } else { 0 })
$recoverOn
p2sr_test_drive $driven
$hold
p2sr_wait 10
p2sr_compare wr
p2sr_practice_partner $($run.Map)
p2sr_wait_event map_loaded 180
p2sr_wait_event level_start 60
p2sr_wait_event cm_timer_start 120
p2sr_feature ss_fullscreen_active 0
$debugOn
$(if ($Debug) { "p2sr_wait_seconds 1`n$portals" })
p2sr_wait_seconds $seconds
$portals
$(if ($Debug) { "p2sr_debug_drive`np2sr_test_capture $label" })
p2sr_status
p2sr_wait 2
p2sr_test_drive off
p2sr_feature recorded_partner 0
p2sr_pass
"@)
        $arguments = @{ Script = $script; DataFolder = $data; TimeoutSeconds = 300; Fast = -not $RealTime }
        if ($Build) { $arguments.Build = $Build }
        if ($Game) { $arguments.Game = $Game }
        Write-Host "== $($run.Name), partner $side$(if ($one.Id) { ", player from $($one.Id)" })"
        & (Join-Path $repo 'scripts/game_test.ps1') @arguments 6>&1 | Out-Null
        $passed = $LASTEXITCODE -eq 0
        $console = Join-Path $data 'logs/console.log'
        $lines = if (Test-Path -LiteralPath $console) {
            @(Get-Content -LiteralPath $console -Encoding UTF8)
        } else {
            @()
        }
        $lines |
            Where-Object {
                $_ -match 'recorded_partner|test_drive|partner body|run finished|opened at server tick|prop_portal|event portal_placed|p2sr_debug_drive'
            } |
            Set-Content -LiteralPath (Join-Path $Out "$label.log") -Encoding UTF8

        $plays = Get-All $lines "recorded_partner: \S+ plays \w+ from .+?'s demo .*?, its board time (\d+) ticks"
        $finish = Get-All $lines 'run finished: .+? ((?:\d+:)?\d+\.\d+),'
        $outcomes = Get-All $lines "recorded_partner: of its run's (\d+) outcomes, (\d+) happened in our game, (\d+) were done for it and (\d+) were missed"
        $placed = Get-All $lines 'recorded_partner: placed (\d+) units away by a teleport at run tick (\d+)'
        $off = Get-All $lines 'recorded_partner: off its run after each server tick: ([\d.]+) units on average over \d+ ticks, ([\d.]+) at most at run tick (\d+); (\d+) portal trips'
        $refused = Get-All $lines 'recorded_partner: the game refused to place it'
        $stood = Get-All $lines 'recorded_partner: stands at track tick (\d+) \(server tick \d+\) for its (\w+ \w+) link \((.*)\)'
        $wentOn = Get-All $lines 'recorded_partner: goes on from track tick (\d+) after (\d+) ticks standing'

        # a stand it never went on from: it stood for good.
        $forGood = @(
            $stood |
                Where-Object {
                    $tick = $_.Groups[1].Value; -not ($wentOn | Where-Object { $_.Groups[1].Value -eq $tick })
                }
        )
        $body = Get-Body $lines 'recorded_partner'
        $driveBody = Get-Body $lines 'test_drive'
        $missed = Get-All $lines "recorded_partner: its (.+?) at run tick (\d+).*? didn't (?:happen|land) in our game, and"
        $driveDied = Get-All $lines 'test_drive: player \d stands on its run again'
        $driveDiedWithRun = Get-All $lines 'test_drive: player \d died where its run did'
        $drivePlaced = Get-All $lines 'test_drive: placed (\d+) units away by a teleport at run tick'
        $driveOff = Get-All $lines 'test_drive: off its run after each server tick: ([\d.]+) units on average over \d+ ticks, ([\d.]+) at most'

        $wr = if ($plays.Count) { [int]$plays[-1].Groups[1].Value } else { -1 }
        $time = if ($finish.Count) { ConvertTo-Ticks $finish[-1].Groups[1].Value } else { -1 }
        $counts = if ($outcomes.Count) { $outcomes[-1] } else { $null }

        # a run without outcomes reports none.
        $none = if ($plays.Count) { '0' } else { '?' }
        $behind = if ($time -ge 0 -and $wr -ge 0) { $time - $(if ($one.Id) { $one.Ticks } else { $wr }) } else { $null }
        $wentBack = Get-WentBack $lines
        $start = Get-Start $lines
        $recovers = (Get-All $lines 'recorded_partner: the ground to walk back over: \d+ places').Count -gt 0
        $fails = @()
        if (-not $lines.Count) {
            $fails += 'the game left no log'
        } elseif (-not $plays.Count) {
            $fails += 'the partner never played'
        } elseif ($time -lt 0) {
            $fails += 'no finish'
        }
        if ($driveDied.Count) { $fails += 'player died' }
        if ($Late -gt 0) {
            if ($forGood.Count) { $fails += 'stood for good' }
            if ($counts -and [int]$counts.Groups[4].Value -gt 0) { $fails += 'missed' }
        } else {
            if ($stood.Count) { $fails += 'stood' }
            if ($body.Longest -gt 2) { $fails += 'body stood' }
            if ($body.Fell -ne '0') { $fails += 'fell' }
            if ($driveBody.Longest -gt 2) { $fails += "player's body stood" }
            if ($driveBody.Fell -ne '0') { $fails += 'player fell' }
            if ($null -ne $behind -and $behind -gt 6) { $fails += 'behind' }
        }
        $recoverFails = @(
            if ($Recover -and $plays.Count -and -not $recovers) { 'recovery was off' }
            # against another run a try that follows the driven player's own fall or death isn't the partner's fault.
            $players = if ($one.Id) { Get-PlayersTries $lines } else { 0 }
            if ($wentBack -ne $(if ($players) { "next try $players" } else { '0' })) { 'went back' }
        )
        $fails += $recoverFails
        $row = [ordered]@{
            Map       = $run.Name
            Partner   = $side
            Result    = if ($one.Id) {
                Get-Verdict $lines (
                    $time -ge 0
                ) $passed $(
                    if ($forGood.Count) {
                        $forGood[-1].Groups[2].Value + ' ' + $forGood[-1].Groups[3].Value
                    } else {
                        ''
                    }
                ) $(
                    if ($otherRoute -contains $one.Id) {
                        'other'
                    } elseif ($unsure -contains $one.Id) {
                        'unsure'
                    } else {
                        'record'
                    }
                )
            } elseif ($fails.Count) {
                'FAIL: ' + ($fails -join ', ') + $(
                    if ($start -notin 'on its tick', '?') { " (the run started $start)" }
                )
            } else {
                'pass'
            }
            Finished  = if ($time -ge 0) { 'yes' } else { 'no' }
            Start     = $start
            Time      = if ($time -ge 0) { "$time" } else { '-' }
            WR        = if ($wr -ge 0) { "$wr" } else { '?' }
            Behind    = if ($null -ne $behind) { "$behind" } else { '-' }
            Outcomes  = if ($counts) { $counts.Groups[1].Value } else { $none }
            Landed    = if ($counts) { $counts.Groups[2].Value } else { $none }
            DoneForIt = if ($counts) { $counts.Groups[3].Value } else { $none }
            Missed    = if ($counts) { $counts.Groups[4].Value } else { $none }
            Teleports = "$($placed.Count)"
            Off       = if ($off.Count) {
                "$($off[-1].Groups[1].Value) avg, $($off[-1].Groups[2].Value) max@$($off[-1].Groups[3].Value), $($off[-1].Groups[4].Value) portal trips"
            } else {
                '-'
            }
            Refused   = if ($refused.Count) { 'yes' } else { 'no' }
            Stood     = if ($forGood.Count) {
                (
                    $forGood | ForEach-Object { "$($_.Groups[2].Value) $($_.Groups[3].Value)@$($_.Groups[1].Value)" }
                ) -join ', '
            } else {
                '0'
            }
            Waited    = "$(($wentOn | ForEach-Object { [int]$_.Groups[2].Value } | Measure-Object -Sum).Sum + 0)"
            Body      = $body.Stood
            Fell      = $body.Fell
            Player    = "$($drivePlaced.Count) teleports" + $(
                if ($driveOff.Count) {
                    ", off $($driveOff[-1].Groups[1].Value) avg, $($driveOff[-1].Groups[2].Value) max"
                } else {
                    ''
                }
            ) + "; stood $($driveBody.Stood); fell $($driveBody.Fell); died $($driveDied.Count)" + $(
                if ($driveDiedWithRun.Count) { ", with its run $($driveDiedWithRun.Count)" }
            )
            Misses    = ($missed | ForEach-Object { "$($_.Groups[1].Value)@$($_.Groups[2].Value)" }) -join ', '
        }
        if ($Recover) { $row.Insert(3, 'Went back', $(if ($recovers) { $wentBack } else { '?' })) }

        if ($one.Id -and $recoverFails.Count) {
            $row.Result = "FAIL: $($recoverFails -join ', ') ($($row.Result))"
        }
        if ($one.Id) { $row.Insert(2, 'PlayerRun', "$($one.Id) ($($one.Ticks))") }
        $rows += [pscustomobject]$row
        Write-Host (($row.GetEnumerator() | ForEach-Object { "$($_.Key) $($_.Value)" }) -join '; ')
        if ($Debug) {
            Copy-Item -Path (Join-Path $data 'logs/*.bmp') -Destination $Out -ErrorAction SilentlyContinue
            if (Test-Path -LiteralPath $console) {
                Copy-Item -LiteralPath $console -Destination (Join-Path $Out "$label.console.log")
            }
        }
        Remove-Item -LiteralPath $data -Recurse -Force -ErrorAction Continue
    }
}

$header = '| ' + (($rows[0].PSObject.Properties.Name) -join ' | ') + ' |'
$table = @($header, ('|' + ('---|' * $rows[0].PSObject.Properties.Name.Count)))
$table += $rows | ForEach-Object { '| ' + (($_.PSObject.Properties.Value) -join ' | ') + ' |' }
$table | Set-Content -LiteralPath (Join-Path $Out 'table.md') -Encoding UTF8
$table | ForEach-Object { Write-Host $_ }
Write-Host "logs in $Out"
if (@($rows | Where-Object { $_.Result -match '^(FAIL|fell)' }).Count) { exit 1 }
