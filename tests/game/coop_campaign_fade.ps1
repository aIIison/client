#!/usr/bin/env pwsh
# A player's model fades out and in on this client alone: runs
# tests/game/coop_campaign_fade.cfg through scripts/game_test.ps1, hidden,
# then checks the run's console.log:
# - live, each robot's alpha (the "set" value) falls from the game's own to 0
#   over about 0.3 s, a frame at a time, and climbs back, then the game's own
#   alpha property is given back;
# - on every live line the render fields the client received for the robot
#   and the server's own fields stay what they were: nothing the server sends
#   changed;
# - played back, the demo recorded during the fade carries the same fields on
#   every frame: nothing the demo recorded changed. both robots were faded
#   out when the level before it ended, and neither is in the playback;
# - in the recording the robot's body and gun never change by more than a third
#   of themselves from one frame to the next, and the shadow is gone with them
#   (a busy computer leaves holes in the recording, which fail the test too);
# - nothing under the game install changed (its file list, sizes and times),
#   but the steam_appid.txt the game rewrites itself.
# Exit code 0 when every check passed.
#
#   pwsh tests/game/coop_campaign_fade.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/game_process.ps1')
. (Join-Path $repo 'scripts/lib/test_checks.ps1')
if (-not $Game) { $Game = Find-GameRoot }

# every file of the install with its size and time, but the one the game writes itself.
function Get-GameFiles {
    $own = Join-Path $Game 'steam_appid.txt'
    Get-ChildItem -LiteralPath $Game -Recurse -File -Force |
        Where-Object { $_.FullName -ne $own } |
        ForEach-Object { "$($_.FullName.Substring($Game.Length))|$($_.Length)|$($_.LastWriteTimeUtc.Ticks)" } |
        Sort-Object
}

# where the first value that passes stands, from a place on; -1 for none.
function Find-First([int[]]$Values, [int]$From, [scriptblock]$Passes) {
    for ($i = [math]::Max($From, 0); $i -lt $Values.Count; ++$i) {
        if (& $Passes $Values[$i]) { return $i }
    }
    return -1
}

# whether no value is on the wrong side of the one before it.
function Test-Steady([int[]]$Values, [switch]$Rising) {
    for ($i = 1; $i -lt $Values.Count; ++$i) {
        $step = $Values[$i] - $Values[$i - 1]
        if ($Rising -and $step -lt 0) { return $false }
        if (-not $Rising -and $step -gt 0) { return $false }
    }
    return $true
}

# -- the run --

$before = @(Get-GameFiles)
$data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-data-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Force -Path $data | Out-Null

$arguments = @{
    Script = (Join-Path $PSScriptRoot 'coop_campaign_fade.cfg')
    DataFolder = $data
    Game = $Game
    TimeoutSeconds = 300
}
if ($Build) { $arguments.Build = $Build }
$output = & (Join-Path $repo 'scripts/game_test.ps1') @arguments 6>&1 | ForEach-Object { "$_" }
$passed = $LASTEXITCODE -eq 0
$output | ForEach-Object { Write-Host $_ }

$failed = $false
Test-Reading 'the game test ran to its end' $passed "user data in $data"

$changed = @(Compare-Object $before @(Get-GameFiles) | ForEach-Object { $_.InputObject })
Test-Reading 'nothing under the game install changed' (
    $changed.Count -eq 0
) "$($before.Count) files, $($changed.Count) differences $(($changed | Select-Object -First 5) -join ', ')"

# -- the lines of p2sr_debug_fade --

$console = Join-Path $data 'logs/console.log'
$lines = if (Test-Path -LiteralPath $console) { @(Get-Content -LiteralPath $console -Encoding UTF8) } else { @() }
$pattern = '\[p2sr\] fade player (?<player>\d): shown [0-9.]+ set (?<set>-?\d+); ' +
    'received alpha (?<alpha>-?\d+) mode (?<mode>-?\d+) fx (?<fx>-?\d+); ' +
    'server alpha (?<serverAlpha>-?\d+) mode (?<serverMode>-?\d+) fx (?<serverFx>-?\d+); ' +
    'demo (?<demo>\d) tick (?<tick>-?\d+); ' +
    'weapon (?<gun>-?\d+) faded (?<gunSet>-?\d+) alpha (?<gunAlpha>-?\d+) mode (?<gunMode>-?\d+) ' +
    'fx (?<gunFx>-?\d+) clone (?<clone>\d)'

$fades = @(
    $lines |
        ForEach-Object { [regex]::Match($_, $pattern) } |
        Where-Object Success |
        ForEach-Object {
            $part = $_.Groups
            [pscustomobject]@{
                Player = [int]$part['player'].Value
                Set = [int]$part['set'].Value
                Received = "$($part['alpha'])/$($part['mode'])/$($part['fx'])"
                Server = "$($part['serverAlpha'])/$($part['serverMode'])/$($part['serverFx'])"
                Demo = $part['demo'].Value -eq '1'
                Tick = [int]$part['tick'].Value
                Gun = [int]$part['gun'].Value
                GunSet = [int]$part['gunSet'].Value
                GunFields = "$($part['gunAlpha'])/$($part['gunMode'])/$($part['gunFx'])"
                Clone = $part['clone'].Value -eq '1'
            }
        }
)

# the fade itself: out from the first frame it is set to the first at 0, and back in from then to the first where the
# game's own is there again.
function Test-Fade([int]$Player, [object[]]$Live) {
    $sets = @($Live | ForEach-Object { $_.Set })
    $outStart = Find-First $sets 0 { param($value) $value -ge 0 }
    $gone = Find-First $sets 0 { param($value) $value -eq 0 }
    $backStart = if ($gone -ge 0) { Find-First $sets $gone { param($value) $value -gt 0 } } else { -1 }
    $back = if ($backStart -ge 0) { Find-First $sets $backStart { param($value) $value -lt 0 } } else { -1 }

    $whole = $outStart -ge 0 -and $gone -gt $outStart -and $back -gt $backStart
    Test-Reading "player $Player faded out to 0 and back, then given back" $whole (
        "set values: $(($sets | Select-Object -Unique) -join ' ')"
    )
    if (-not $whole) { return }

    # the frames run at 60 a second: 0.3 s is 18 of them.
    $falling = @($sets[$outStart..$gone])
    $rising = @($sets[$backStart..($back - 1)])
    Test-Reading "player $Player fades out a frame at a time" (
        (Test-Steady $falling) -and $falling.Count -ge 6
    ) ($falling -join ' ')
    Test-Reading "player $Player fades in a frame at a time" (
        (Test-Steady $rising -Rising) -and $rising.Count -ge 6
    ) ($rising -join ' ')
    Test-Reading "player $Player takes about 0.3 s each way" (
        $falling.Count -le 24 -and $rising.Count -le 24
    ) "$($falling.Count) frames out, $($rising.Count) in"

    # the gun in a robot's hands is drawn by the weapon's clone, faded too.
    $fading = @($Live[$outStart..($back - 1)])
    $unfaded = @($fading | Where-Object { $_.Gun -lt 0 -or $_.GunSet -ne $_.Gun -or -not $_.Clone })
    Test-Reading "player $Player's portal gun fades with it" (
        $unfaded.Count -eq 0 -and $Live[$back].GunSet -eq -1
    ) "$($fading.Count) frames, $($unfaded.Count) without the gun or its clone; after: $($Live[$back].GunSet)"
}

# the values one of the lines' parts had, each once.
function Get-Unique([object[]]$From, [string]$Part) {
    return , @($From | ForEach-Object { $_.$Part } | Select-Object -Unique)
}

foreach ($player in 0, 1) {
    $known = @($fades | Where-Object { $_.Player -eq $player -and $_.Received -notmatch '^-1' })
    $live = @($known | Where-Object { -not $_.Demo })
    $played = @($known | Where-Object { $_.Demo })
    if ($live.Count -lt 20) {
        Test-Reading "player $player traced live" $false "$($live.Count) lines"
        continue
    }

    Test-Fade $player $live

    # what the server has and sends.
    $received = Get-Unique $live 'Received'
    $server = Get-Unique $live 'Server'
    $gunFields = Get-Unique @($live | Where-Object { $_.Gun -ge 0 }) 'GunFields'
    Test-Reading "player $player's received render fields never changed live" (
        $received.Count -eq 1
    ) "alpha/mode/fx: $($received -join ', ')"
    Test-Reading "player $player's server render fields never changed, and are what the client received" (
        $server.Count -eq 1 -and $server[0] -eq $received[0]
    ) "alpha/mode/fx: $($server -join ', ')"
    Test-Reading "player $player's portal gun's received render fields never changed live" (
        $gunFields.Count -eq 1 -and $gunFields[0] -notmatch '-1'
    ) "alpha/mode/fx: $($gunFields -join ', ')"

    # what the demo recorded.
    $recorded = Get-Unique $played 'Received'
    $playedSets = Get-Unique $played 'Set'
    $ticks = if ($played.Count) { "ticks $($played[0].Tick) to $($played[-1].Tick)" } else { 'no ticks' }
    Test-Reading "player $player's demo fields never changed" (
        $played.Count -ge 100 -and $recorded.Count -eq 1 -and $recorded[0] -eq $received[0]
    ) "$($played.Count) frames played, $ticks, alpha/mode/fx: $($recorded -join ', ')"
    Test-Reading "player $player isn't faded in playback" (
        $playedSets.Count -eq 1 -and $playedSets[0] -eq -1
    ) "set: $($playedSets -join ' ')"
}

foreach ($capture in 'coop_fade_shown', 'coop_fade_half', 'coop_fade_out', 'coop_fade_in') {
    $file = Join-Path $data "logs/$capture.bmp"
    Test-Reading "capture $capture" (Test-Path -LiteralPath $file) $file
}

# -- the recording --

Add-Type -Path (Join-Path $repo 'scripts/lib/qoi_picture.cs')

# where orange's body, the gun in its hands and its shadow are, as parts of the picture's width and height.
$places = [ordered]@{
    body = 0.475, 0.382, 0.508, 0.458
    gun = 0.519, 0.431, 0.539, 0.451
    shadow = 0.332, 0.556, 0.371, 0.597
}

# the recording's frames in order: the sixtieth of a second each is of, and how bright each place is in it.
function Get-Film {
    [double[][]]$boxes = @($places.Values | ForEach-Object { , [double[]]$_ })
    foreach ($file in Get-ChildItem -LiteralPath (Join-Path $data 'logs') -Filter 'coop_fade_film_*.qoi' | Sort-Object Name) {
        $means = [QoiPicture]::Brightness($file.FullName, $boxes)
        [pscustomobject]@{ Step = [int]($file.BaseName -split '_')[-1]; body = $means[0]; gun = $means[1]; shadow = $means[2] }
    }
}

# how bright a place is with the robot, without it (the frame that differs most from that) and at the end.
function Get-Turn([double[]]$Values) {
    $shown = $Values[0]
    $gone = $Values | Sort-Object { [math]::Abs($_ - $shown) } | Select-Object -Last 1
    return [pscustomobject]@{ Shown = $shown; Gone = $gone; Back = $Values[-1]; Whole = [math]::Abs($gone - $shown) }
}

# a part of the robot fades evenly.
function Test-Even([string]$Place, [object[]]$Film) {
    [double[]]$values = @($Film | ForEach-Object { $_.$Place })
    $turn = Get-Turn $values
    $steps = @(for ($i = 1; $i -lt $values.Count; ++$i) { [math]::Abs($values[$i] - $values[$i - 1]) })
    $most = ($steps | Measure-Object -Maximum).Maximum

    Test-Reading "orange's $Place never changes by more than a third in a frame" (
        $turn.Whole -ge 30 -and $most -le $turn.Whole / 3
    ) ('{0:0} with it, {1:0} without, at most {2:0.0} in a frame: {3}' -f $turn.Shown, $turn.Gone, $most,
        (($values | ForEach-Object { '{0:0}' -f $_ }) -join ' '))
    Test-Reading "orange's $Place is back at the end" ([math]::Abs($turn.Back - $turn.Shown) -le $turn.Whole / 4) (
        '{0:0}' -f $turn.Back
    )
}

$film = @(Get-Film)
$holes = @(for ($i = 1; $i -lt $film.Count; ++$i) { $film[$i].Step - $film[$i - 1].Step })
$longest = [int]($holes | Measure-Object -Maximum).Maximum
Test-Reading 'the fade was recorded without holes' (
    $film.Count -ge 80 -and $longest -le 3
) "$($film.Count) frames, at most $longest sixtieths apart"

if ($film.Count -ge 2) {
    Test-Even 'body' $film
    Test-Even 'gun' $film

    # the floor is a fifth brighter without it.
    $shadow = Get-Turn @($film | ForEach-Object { $_.shadow })
    Test-Reading "orange's shadow goes and comes back with it" (
        $shadow.Gone -ge $shadow.Shown * 1.12 -and $shadow.Back -le $shadow.Shown * 1.06
    ) ('the floor: {0:0} with it, {1:0} without, {2:0} at the end' -f $shadow.Shown, $shadow.Gone, $shadow.Back)
}

Write-Host "$(if ($failed) { 'FAIL' } else { 'PASS' }) (user data kept in $data)"
exit $(if ($failed) { 1 } else { 0 })
