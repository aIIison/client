#!/usr/bin/env pwsh
# A watched single player demo's jumps land only on ticks that play aligned:
# runs tests/game/demo_seek_parity.cfg through scripts/game_test.ps1
# with a user data folder of its own, then checks the run's console.log. The
# demo's first packet tick says which parity its frames show once aligned;
# every jump aims at the first packet tick's parity, plays a tick a frame from
# its target until it runs on aligned (the "jumped ... aligned" line), the
# frames after that show the aligned parity, and the start fix never has to
# hold a tick again.
# Exit code 0 when every check passed.
#
#   powershell -NoProfile -File tests/game/demo_seek_parity.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/test_settings.ps1')

# the run's own user data, never the player's. the client's detail lines stay
# on through every map: a held row lets go when the level ends.
$data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-data-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Force -Path $data | Out-Null
Write-TestSettings $data "console_details = 1`n"

$arguments = @{ Script = (Join-Path $PSScriptRoot 'demo_seek_parity.cfg'); DataFolder = $data; TimeoutSeconds = 420 }
if ($Build) { $arguments.Build = $Build }
if ($Game) { $arguments.Game = $Game }
$output = & (Join-Path $repo 'scripts/game_test.ps1') @arguments 6>&1 | ForEach-Object { "$_" }
$output | ForEach-Object { Write-Host $_ }
if ($LASTEXITCODE -ne 0) {
    Write-Host "FAIL: the game test itself failed (user data kept in $data)"
    exit 1
}

$console = Join-Path $data 'logs/console.log'
if (-not (Test-Path -LiteralPath $console)) {
    Write-Host "FAIL: no console.log at $console"
    exit 1
}
$lines = @(Get-Content -LiteralPath $console -Encoding UTF8)
$failed = $false
function Test-Check([string]$name, [bool]$ok, [string]$detail) {
    if ($ok) { Write-Host "ok: $name ($detail)" } else { Write-Host "FAIL: $name ($detail)"; $script:failed = $true }
}

$first = $lines |
    ForEach-Object {
        [regex]::Match($_, '\[p2sr\] demo: aligning the start of sp_a1_intro3 \(first packet tick (\d+)\)')
    } |
    Where-Object Success |
    Select-Object -Last 1
$started = $lines |
    ForEach-Object { [regex]::Match($_, '\[p2sr\] demo: started aligned at tick (\d+)') } |
    Where-Object Success |
    Select-Object -Last 1
Test-Check 'the demo started aligned' (
    $null -ne $first -and $null -ne $started
) $(
    if ($started) { "$($first.Value); $($started.Value)" } else { 'no line' }
)
if (-not $first -or -not $started) {
    Write-Host "user data kept in $data"
    exit 1
}
$targetParity = [int]$first.Groups[1].Value % 2
$framesParity = 1 - $targetParity

# each jump: the control's line with where it went, then the frames' positions
# up to the next jump, and whether the start fix held a tick again meanwhile.
$jumps = @()
$current = $null
foreach ($line in $lines) {
    $control = [regex]::Match($line, '\[p2sr\] playback: (seek_to -?\d+|seek -?\d+|restart|step) *, at (\d+)')
    if ($control.Success) {
        $current = [pscustomobject]@{
            Name = $control.Groups[1].Value
            Target = [int]$control.Groups[2].Value
            Frames = @()
            Again = $false
            Landed = $false
        }
        $jumps += $current
        continue
    }
    if (-not $current) { continue }
    $state = [regex]::Match($line, '\[p2sr\] playback: showing, position (\d+) of')
    if ($state.Success) { $current.Frames += [int]$state.Groups[1].Value }
    if ($line -match '\[p2sr\] demo: aligned again by tick') { $current.Again = $true }
    if ($line -match '\[p2sr\] demo: jumped to tick \d+, aligned') { $current.Landed = $true }
}

Test-Check 'every jump ran' ($jumps.Count -eq 9) "$($jumps.Count) jumps"
foreach ($jump in $jumps) {
    $frames = $jump.Frames
    $targetOk = ($jump.Target % 2) -eq $targetParity
    # the frames after it: a paused frame step shows its own tick (and stays
    # held until the demo runs on); playing, the first frames may be the held
    # ticks, then the aligned parity.
    if ($jump.Name -eq 'step') {
        $framesOk = $frames.Count -ge 1 -and $frames[-1] -eq $jump.Target
    } else {
        $framesOk = $jump.Landed
        $framesOk = $framesOk -and
            $frames.Count -ge 6 -and
            @($frames | Select-Object -Skip 4 | Where-Object { ($_ % 2) -ne $framesParity }).Count -eq 0
    }
    Test-Check "$($jump.Name) lands aligned" (
        $targetOk -and $framesOk -and -not $jump.Again
    ) "to $($jump.Target), frames $($frames -join ' '), landed $($jump.Landed), held again $($jump.Again)"
}

if ($failed) {
    Write-Host "user data kept in $data"
    exit 1
}
Remove-Item -LiteralPath $data -Recurse -Force -ErrorAction Continue
Write-Host 'PASS'
exit 0
