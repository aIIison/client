#!/usr/bin/env pwsh
# A player's model fades out and in on this client alone (#1419, E5): runs
# tests/game/coop_campaign_fade.cfg through scripts/game_test.ps1, hidden,
# then checks the run's console.log:
# - live, each robot's alpha (the "set" value) falls from the game's own to 0
#   over about 0.3 s, a frame at a time, and climbs back, then the game's own
#   alpha property is given back;
# - on every live line the render fields the client received for the robot
#   and the server's own fields stay what they were: nothing the server sends
#   changed;
# - played back, the demo recorded during the fade carries the same fields on
#   every frame: nothing the demo recorded changed;
# - nothing under the game install changed (its file list, sizes and times),
#   but the steam_appid.txt the game rewrites itself.
# Exit code 0 when every check passed.
#
#   powershell -NoProfile -File tests/game/coop_campaign_fade.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/game_process.ps1')
if (-not $Game) { $Game = Find-GameRoot }

# the game rewrites its own steam_appid.txt when it starts (decisions: allowed).
function Get-GameFiles {
    Get-ChildItem -LiteralPath $Game -Recurse -File -Force | Where-Object { $_.FullName -ne (Join-Path $Game 'steam_appid.txt') } | ForEach-Object { "$($_.FullName.Substring($Game.Length))|$($_.Length)|$($_.LastWriteTimeUtc.Ticks)" } | Sort-Object
}
$before = @(Get-GameFiles)

$data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-data-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Force -Path $data | Out-Null
$arguments = @{ Script = (Join-Path $PSScriptRoot 'coop_campaign_fade.cfg'); DataFolder = $data; Game = $Game; TimeoutSeconds = 300 }
if ($Build) { $arguments.Build = $Build }
$output = & (Join-Path $repo 'scripts/game_test.ps1') @arguments 6>&1 | ForEach-Object { "$_" }
$output | ForEach-Object { Write-Host $_ }
$passed = $LASTEXITCODE -eq 0
$after = @(Get-GameFiles)

$failed = $false
function Test-Check([string]$name, [bool]$ok, [string]$detail) {
    if ($ok) { Write-Host "ok: $name ($detail)" } else { Write-Host "FAIL: $name ($detail)"; $script:failed = $true }
}
Test-Check 'the game test ran to its end' $passed "user data in $data"
$changed = @(Compare-Object $before $after)
Test-Check 'nothing under the game install changed' ($changed.Count -eq 0) "$($before.Count) files; $($changed.Count) differences $(($changed | Select-Object -First 5 | ForEach-Object { $_.InputObject }) -join ', ')"

$console = Join-Path $data 'logs/console.log'
$lines = if (Test-Path -LiteralPath $console) { @(Get-Content -LiteralPath $console -Encoding UTF8) } else { @() }
$pattern = '\[p2sr\] fade player (\d): shown ([0-9.]+) set (-?\d+); received alpha (-?\d+) mode (-?\d+) fx (-?\d+); server alpha (-?\d+) mode (-?\d+) fx (-?\d+); demo (\d) tick (-?\d+); weapon (-?\d+) faded (-?\d+) alpha (-?\d+) mode (-?\d+) fx (-?\d+) clone (\d)'
$fades = @($lines | ForEach-Object { [regex]::Match($_, $pattern) } | Where-Object Success | ForEach-Object {
        [pscustomobject]@{
            Player = [int]$_.Groups[1].Value; Shown = [double]::Parse($_.Groups[2].Value, [Globalization.CultureInfo]::InvariantCulture); Set = [int]$_.Groups[3].Value
            Received = "$($_.Groups[4].Value)/$($_.Groups[5].Value)/$($_.Groups[6].Value)"; Server = "$($_.Groups[7].Value)/$($_.Groups[8].Value)/$($_.Groups[9].Value)"
            Demo = $_.Groups[10].Value -eq '1'; Tick = [int]$_.Groups[11].Value
            Weapon = [int]$_.Groups[12].Value; WeaponSet = [int]$_.Groups[13].Value; WeaponFields = "$($_.Groups[14].Value)/$($_.Groups[15].Value)/$($_.Groups[16].Value)"; Clone = $_.Groups[17].Value -eq '1'
        } })

foreach ($player in 0, 1) {
    $live = @($fades | Where-Object { $_.Player -eq $player -and -not $_.Demo -and $_.Received -notmatch '^-1' })
    $played = @($fades | Where-Object { $_.Player -eq $player -and $_.Demo -and $_.Received -notmatch '^-1' })
    if ($live.Count -lt 20) { Test-Check "player $player traced live" $false "$($live.Count) lines"; continue }

    # the fade's frames: out from the first one below 1 to the first at 0,
    # back in from then to the first given back (-1) again.
    $sets = @($live | ForEach-Object { $_.Set })
    $outStart = [array]::FindIndex($sets, [Predicate[int]] { param($v) $v -ge 0 })
    $gone = [array]::FindIndex($sets, [Predicate[int]] { param($v) $v -eq 0 })
    $backStart = if ($gone -ge 0) { [array]::FindIndex($sets, $gone, [Predicate[int]] { param($v) $v -gt 0 }) } else { -1 }
    $back = if ($backStart -ge 0) { [array]::FindIndex($sets, $backStart, [Predicate[int]] { param($v) $v -lt 0 }) } else { -1 }
    $ok = $outStart -ge 0 -and $gone -gt $outStart -and $backStart -gt $gone -and $back -gt $backStart
    Test-Check "player $player faded out to 0 and back, then given back" $ok "set values: $(($sets | Select-Object -Unique) -join ' ')"
    if ($ok) {
        $falling = @($sets[$outStart..$gone])
        $rising = @($sets[$backStart..($back - 1)])
        $smoothOut = $true; for ($i = 1; $i -lt $falling.Count; ++$i) { if ($falling[$i] -gt $falling[$i - 1]) { $smoothOut = $false } }
        $smoothIn = $true; for ($i = 1; $i -lt $rising.Count; ++$i) { if ($rising[$i] -lt $rising[$i - 1]) { $smoothIn = $false } }
        Test-Check "player $player fades out a frame at a time" ($smoothOut -and $falling.Count -ge 6) "$($falling -join ' ')"
        Test-Check "player $player fades in a frame at a time" ($smoothIn -and $rising.Count -ge 6) "$($rising -join ' ')"
        # the frames run at 60 a second: 0.3 s is 18 of them.
        Test-Check "player $player takes about 0.3 s each way" ($falling.Count -le 24 -and $rising.Count -le 24) "$($falling.Count) frames out, $($rising.Count) in"
        $fading = @($live[$outStart..($back - 1)])
        # the gun in a robot's hands is drawn by the weapon's clone, faded too.
        $unfaded = @($fading | Where-Object { $_.Weapon -lt 0 -or $_.WeaponSet -ne $_.Weapon -or -not $_.Clone })
        Test-Check "player $player's portal gun fades with it" ($unfaded.Count -eq 0 -and $live[$back].WeaponSet -eq -1) "$($fading.Count) frames, $($unfaded.Count) without the gun or its clone; after: $($live[$back].WeaponSet)"
    }

    $received = @($live | ForEach-Object { $_.Received } | Select-Object -Unique)
    $server = @($live | ForEach-Object { $_.Server } | Select-Object -Unique)
    Test-Check "player $player's received render fields never changed live" ($received.Count -eq 1) "alpha/mode/fx: $($received -join ', ')"
    Test-Check "player $player's server render fields never changed" ($server.Count -eq 1 -and $server[0] -notmatch '-1') "alpha/mode/fx: $($server -join ', ')"
    $weaponFields = @($live | Where-Object { $_.Weapon -ge 0 } | ForEach-Object { $_.WeaponFields } | Select-Object -Unique)
    Test-Check "player $player's portal gun's received render fields never changed live" ($weaponFields.Count -eq 1 -and $weaponFields[0] -notmatch '-1') "alpha/mode/fx: $($weaponFields -join ', ')"
    Test-Check "player $player's server fields are what the client received" ($server.Count -eq 1 -and $received.Count -eq 1 -and $server[0] -eq $received[0]) "$server / $received"

    $recorded = @($played | ForEach-Object { $_.Received } | Select-Object -Unique)
    $playedSets = @($played | ForEach-Object { $_.Set } | Select-Object -Unique)
    $ticks = if ($played.Count) { "ticks $($played[0].Tick) to $($played[-1].Tick)" } else { 'none' }
    Test-Check "player $player's demo fields never changed" ($played.Count -ge 100 -and $recorded.Count -eq 1 -and $recorded[0] -eq $received[0]) "$($played.Count) frames played, $ticks, alpha/mode/fx: $($recorded -join ', ')"
    Test-Check "player $player isn't faded in playback" ($playedSets.Count -eq 1 -and $playedSets[0] -eq -1) "set: $($playedSets -join ' ')"
}

foreach ($capture in 'coop_fade_shown', 'coop_fade_half', 'coop_fade_out', 'coop_fade_in') {
    $file = Join-Path $data "logs/$capture.bmp"
    Test-Check "capture $capture" (Test-Path -LiteralPath $file) $file
}

if ($failed) { Write-Host "FAIL (user data kept in $data)"; exit 1 }
Write-Host "PASS (user data kept in $data)"
exit 0
