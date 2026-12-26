#!/usr/bin/env pwsh
# viewsnaps in two hidden starts that share one user data folder:
# tests/game/viewsnaps.cfg turns the feature on (raw input left alone), arms, divides, resets, checks the auto count
# divider (aiming 1:1, an armed snap divided per axis), and ends with a snap armed; this
# script then ends that game by force (Stop-BackgroundGame, only the process it
# started), never a normal quit; tests/game/viewsnaps_restore.cfg then finds the player's values
# back. Checks the console's lines after each "viewsnaps check" echo.
# Windows and Linux. Exit code 0 when every check holds.
#
#   powershell -File tests/game/viewsnaps.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$runner = Join-Path $repo 'scripts/game_test.ps1'
$data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-viewsnaps-' + [guid]::NewGuid().ToString('N'))
$common = @{ DataFolder = $data }
if ($Build) { $common.Build = $Build }
if ($Game) { $common.Game = $Game }

# each start's game console log (-condebug), which -KeepData copies into the folder.
$console = Join-Path $data 'logs/console.log'
$log = ''
. (Join-Path $repo 'scripts/lib/game_process.ps1')
. (Join-Path $repo 'scripts/lib/test_checks.ps1')
if (-not $Build) { $Build = Get-BuildFolder }

if (-not $Game) { $Game = Find-GameRoot }

# start 1: runs viewsnaps.cfg until its last status line is in the game's console log,
# then ends the game by force with the snap still armed.
New-Item -ItemType Directory -Force -Path (Join-Path $data 'logs') | Out-Null
Initialize-TestConfig -UserData $data -FpsMax 60

# the player's own Repulsion Intro set: the seamshot, then a mini-snap with pitch locked.
$routes = Join-Path $data 'viewsnaps/user'
New-Item -ItemType Directory -Force -Path $routes | Out-Null
$seam = '{ "kind": "mini", "lock": "both", "from_pitch": 0, "from_yaw": -90, "to_pitch": -19.9065, "to_yaw": 174.831, "turn": 0, "hint": "minisnap seamshot" }'
$locked = '{ "kind": "mini", "lock": "yaw", "from_pitch": -19.9065, "from_yaw": 174.831, "to_pitch": 30, "to_yaw": -95.169, "turn": 0, "hint": "" }'
$turn = '{ "kind": "turn", "lock": "both", "from_pitch": 0, "from_yaw": 0, "to_pitch": 0, "to_yaw": 0, "turn": 2, "hint": "" }'
[IO.File]::WriteAllText((Join-Path $routes 'sp_a3_jump_intro.viewsnaps.json'),
    "{ ""version"": 3, ""routes"": [ { ""name"": ""Repulsion Intro"", ""only_in"": ""fullgame"", ""maps"": [ ""sp_a3_jump_intro"" ], ""steps"": [ $seam, $locked, $turn ] } ] }")
$job = 'viewsnaps-' + [guid]::NewGuid().ToString('N').Substring(0, 8)
$started = Start-BackgroundGame -GameRoot $Game -Boot (
    Join-Path $Build $(if ($onWindows) { 'p2sr.exe' } else { 'p2sr' })
) -Job $job -Environment @{
    P2SR_INSTANT_ANSWER = 'without'
} `
    -ArgumentList @('-p2sr_data', $data, '-p2sr_test', (Join-Path $PSScriptRoot 'viewsnaps.cfg'))
try {
    $deadline = (Get-Date).AddSeconds(360)
    $text = ''
    while ((Get-Date) -lt $deadline) {
        $file = Join-Path $started.Profile 'console.log'
        if (Test-Path -LiteralPath $file) {
            $text = (Get-Content -LiteralPath $file -Raw -Encoding UTF8)
            # the Client saves within a second: kill only once state.ini holds the player's values.
            $state = Join-Path $data 'state.ini'
            if ($text -match 'viewsnaps check armed_at_close[\s\S]*divider 500 500, auto off' -and
                (Test-Path -LiteralPath $state) -and
                    ((Get-Content -LiteralPath $state -Raw) -match '(?m)^held_values = "?osensitivity\|[^|]+\|0\.76;')) {
                    break
                }
        }
        if (-not (Test-BackgroundGameRunning $started)) { break }
        Start-Sleep -Milliseconds 500
    }
    $log = $text
} finally {
    Stop-BackgroundGame $started
}

# start 2: the player's values are there, although the config has the armed snap's, as a quit without the client's
# hook on the game's config writer leaves it.
$armed = [regex]::Match([IO.File]::ReadAllText((Join-Path $data 'state.ini')), 'osensitivity\|([^|]+)\|')
$profileFiles = Join-Path $data 'profile'
New-Item -ItemType Directory -Force -Path (Join-Path $profileFiles 'cfg') | Out-Null
[IO.File]::WriteAllText((Join-Path $profileFiles 'cfg/config.cfg'),
    "unbindall`nbind `"ESCAPE`" `"cancelselect`"`nsensitivity `"$($armed.Groups[1].Value)`"`n")
& $runner -Script (Join-Path $PSScriptRoot 'viewsnaps_restore.cfg') -KeepData -ProfileFiles $profileFiles @common | Out-Null
if (Test-Path -LiteralPath $console) { $log += [IO.File]::ReadAllText($console); Remove-Item -LiteralPath $console }

# the client's first status line after a check's echo, when it says this; the game may print lines of its own between.
function Get-Status([string]$Check, [string]$Pattern) {
    $line = Get-After $log "viewsnaps check $Check" 'viewsnap: on,[^\r\n]*'
    if ($line -match $Pattern) { $line } else { $null }
}

# the compilers round differently: Linux may print 180 for -180 and a yaw of -5e-08 for 0.
$checks = [ordered]@{
    'turning on leaves raw input'   = Get-After $log 'viewsnaps check rawinput' '"m_rawinput" = "0"'
    'no key: a CM load arms nothing'= Get-Status 'no_key' 'armed 0 of 1, needs 0 0 counts, sensitivity 2 m_yaw 0\.022, saved none, divider 1 1,'
    'CM load arms Crazy Box'        = Get-After $log 'viewsnaps check cm_armed' 'armed 1 of 1, needs 1 -1 counts, sensitivity [0-9.e+-]+ m_yaw [0-9.e+-]+, saved 2 0\.022 0 0, divider 500 500,'
    'arming sets raw input'         = Get-After $log 'viewsnaps check cm_armed' '"m_rawinput" = "1"'
    'no landing detection: stays armed' = Get-After $log 'viewsnaps check stays_armed' 'armed 1 of 1, needs 1 -1 counts'
    '249 raw counts give none'      = Get-After $log 'viewsnaps check cm_armed' 'divide raw 249 -250 game 0 0'
    '250 raw counts give one'       = Get-After $log 'viewsnaps check cm_armed' 'divide raw 250 -251 game 1 -1'
    'one up one right lands'        = Get-After $log 'viewsnaps check cm_armed' 'view -58\.4480 -?180\.0000 target -58\.4480 -180\.0000 lands'
    'reset puts the exact text back'= Get-After $log 'viewsnaps check reset' 'armed 0 of 1, needs 0 0 counts, sensitivity 2 m_yaw 0\.022, saved none'
    'reset puts raw input back'     = Get-After $log 'viewsnaps check reset' '"m_rawinput" = "0"'
    'divider 1 passes counts'       = Get-After $log 'viewsnaps check reset' 'divide raw 7 -3 game 7 -3'
    'a demo''s load arms nothing'    = Get-Status 'demo_load' 'armed 0 of 1, needs 0 0 counts, sensitivity 2 m_yaw 0\.022, saved none, divider 1 1,'
    'mini-snap arms as srconfigs'   = Get-After $log 'viewsnaps check mini_armed' 'route Repulsion Intro, armed 1 of 3, needs 48 -10 counts, sensitivity 90\.48[0-9]* m_yaw [0-9.]+, saved 2 0\.022 0 0, divider 45 45'
    'mini-snap: 22 raw counts give none' = Get-After $log 'viewsnaps check mini_armed' 'divide raw 22 -22 game 0 0'
    'mini-snap: 48 right 10 up lands' = Get-After $log 'viewsnaps check mini_armed' 'divide raw 2160 -450 game 48 -10[\s\S]*?view -19\.906[0-9] 174\.83[0-9]+ target -19\.9065 174\.8310 lands'
    'pitch-locked mini-snap arms'   = Get-After $log 'viewsnaps check locked_armed' 'armed 2 of 3, needs -45 0 counts, sensitivity 0\.0001 m_yaw [0-9.]+, saved 2 0\.022 0 0, divider 45 45'
    'locked: 45 left lands'         = Get-After $log 'viewsnaps check locked_armed' 'divide raw -2025 0 game -45 0[\s\S]*?view -19\.9065 -95\.169[0-9] target -19\.9065 -95\.1690 lands'
    'locked: pitch barely moves'    = Get-After $log 'viewsnaps check locked_armed' 'divide raw -2025 -40 game -45 -1[\s\S]*?view -19\.9065 -95\.169[0-9] target -19\.9065 -95\.1690 lands'
    'turn arms, pitch held'         = Get-After $log 'viewsnaps check turn_armed' 'armed 3 of 3, .*sensitivity 0\.0001 m_yaw 20000, saved 2 0\.022 0 0, divider 45 45'
    'turn: out and back gives none' = Get-After $log 'viewsnaps check turn_armed' 'divide raw 60 10 -40 -20 game 0 0[\s\S]*?lands \(0 (0|-?[0-9.]+e-0[7-9])\)'
    'turn: 180 is exactly 8 degrees'= Get-After $log 'viewsnaps check turn_armed' 'divide raw 180 0 game 4 0[\s\S]*?lands \(0 -8\)'
    'turn: a wandering hand, 4'     = Get-After $log 'viewsnaps check turn_armed' 'divide raw 100 10 30 -5 -40 3 game 2 0[\s\S]*?lands \(0 -4\)'
    'fullgame run load arms nothing'= Get-After $log 'viewsnaps check fullgame_load' 'armed 0 of 1'
    'auto leaves aiming 1:1'        = Get-After $log 'viewsnaps check auto_on' 'sensitivity 2 m_yaw 0\.022, saved none, divider 1 1, auto on'
    'auto aiming is undivided'      = Get-After $log 'viewsnaps check auto_on' 'divide raw 500 0 game 500 0'
    'auto divides an armed snap'    = Get-After $log 'viewsnaps check auto_armed' 'armed 1 of 1, .*saved 2 0\.022 0 0, divider 2045 1328, auto on'
    'auto: one raw count short'     = Get-After $log 'viewsnaps check auto_armed' 'divide raw 1022 -664 game 0 0'
    'auto: the snap fires'          = Get-After $log 'viewsnaps check auto_armed' 'divide raw 1023 -665 game 1 -1'
    'auto off: fixed divider back'  = Get-After $log 'viewsnaps check auto_off' 'sensitivity 2 m_yaw 0\.022, saved none, divider 1 1, auto off'
    'armed before the restart'      = Get-After $log 'viewsnaps check restart_armed' 'armed 1 of 1, .*saved 2 0\.022 0 0, divider 500 500'
    'a restart puts the values back'= Get-After $log 'viewsnaps check restarted' 'armed 0 of 1, needs 0 0 counts, sensitivity 2 m_yaw 0\.022, saved none, divider 1 1'
    'a key press arms in a run'     = Get-After $log 'viewsnaps check armed_at_close' 'armed 1 of 1, .*saved 0\.76 0\.022 0 0, divider 500 500, auto off'
    'the next start gets 0.76 back' = Get-After $log 'viewsnaps check restored' 'armed 0 of 0, needs 0 0 counts, sensitivity 0\.76 m_yaw 0\.022, saved none'
    'and raw input as it was'       = Get-After $log 'viewsnaps check restored' '"m_rawinput" = "0"'
}

$failed = 0
foreach ($check in $checks.GetEnumerator()) {
    if ($check.Value) {
        Write-Host "ok    $($check.Key): $($check.Value)"
    } else {
        Write-Host "FAIL  $($check.Key)"; $failed++
    }
}

Remove-Item -LiteralPath $data -Recurse -Force -ErrorAction Continue
if ($failed) { Write-Host $log; exit 1 }
exit 0
