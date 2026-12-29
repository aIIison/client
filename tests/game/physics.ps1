#!/usr/bin/env pwsh
# physics: runs tests/game/physics.cfg through scripts/game_test.ps1 and
# compares the three jumps tick by tick: from the tick the player leaves the
# ground, the height and vertical speed on each tick must be the same with
# every performance fix on as with them off. Exit code 0 when they are.
# -Script runs another script that marks its jumps the same way:
# tests/game/physics_save.cfg writes a save in the middle of a slow fall.
#
#   pwsh tests/game/physics.ps1 [-Script tests/game/physics_save.cfg]
#   pwsh tests/game/physics.ps1 -Folder <a kept user data folder>   (only the report)
param(
    [string]$Build = '',
    [string]$Game = '',
    [string]$Script = '',
    [string]$Folder = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)

# with physics.cfg every tick gets a frame of its own, so each jump has to show every tick of the first one. where the
# game stops for a moment, the next frame runs several ticks and shows only its last one.
$allTicks = -not $Script
if (-not $Script) { $Script = Join-Path $PSScriptRoot 'physics.cfg' }

if (-not $Folder) {
    $arguments = @{ Script = $Script; KeepData = $true; TimeoutSeconds = 300 }
    if ($Build) { $arguments.Build = $Build }
    if ($Game) { $arguments.Game = $Game }
    $output = & (Join-Path $repo 'scripts/game_test.ps1') @arguments 6>&1 | ForEach-Object { "$_" }
    $output | ForEach-Object { Write-Host $_ }
    if ($LASTEXITCODE -ne 0) {
        Write-Host 'FAIL: the game test itself failed'
        exit 1
    }
    $kept = $output |
        ForEach-Object { [regex]::Match($_, 'user data kept in (.+)$') } |
        Where-Object Success |
        Select-Object -Last 1
    $Folder = $kept.Groups[1].Value.Trim()
}

$console = Join-Path $Folder 'logs/console.log'
if (-not (Test-Path -LiteralPath $console)) {
    Write-Host "FAIL: no console.log in $Folder"
    exit 1
}

# per jump: the last frame line of each tick (height, vertical speed, ground).
$jumps = [ordered]@{}
$name = $null
foreach ($line in Get-Content -LiteralPath $console) {
    $marker = [regex]::Match($line, '^physics (\S+)\s*$')
    if ($marker.Success) {
        $name = $marker.Groups[1].Value
        $jumps[$name] = [ordered]@{}
        continue
    }
    $frame = [regex]::Match(
        $line, 'event frame frame=\d+ .* tick=(\d+) pos=\S+ \S+ (\S+) vel=\S+ \S+ (\S+) .* ground=(\d)'
    )
    if ($frame.Success -and $name) {
        $jumps[$name][[long]$frame.Groups[1].Value] = '{0} {1} {2}' -f $frame.Groups[2].Value,
            $frame.Groups[3].Value, $frame.Groups[4].Value
    }
}

# from the first airborne tick on, the ticks of the jump until it lands again.
function Get-Jump($ticks) {
    $states = [Collections.Generic.Dictionary[long, string]]::new()
    foreach ($tick in $ticks.Keys) {
        $grounded = $ticks[$tick].EndsWith(' 1')
        if ($grounded -and -not $states.Count) { continue }
        $states[$tick] = $ticks[$tick]
        if ($grounded) { break }
    }
    return , $states
}

# how many ticks later the second jump is, by the first state both have. a jump falls faster on every tick, so it has
# no state twice.
function Get-Delay($first, $second) {
    foreach ($tick in $second.Keys) {
        foreach ($other in $first.Keys) {
            if ($first[$other] -eq $second[$tick]) { return $tick - $other }
        }
    }
    return $null
}

# two jumps are compared on the ticks that both show.
$failed = $false
$reference = $null
foreach ($name in $jumps.Keys) {
    $jump = Get-Jump $jumps[$name]
    $peak = ($jump.Values | ForEach-Object { [double]($_.Split(' ')[0]) } | Measure-Object -Maximum).Maximum
    Write-Host ('{0,-8} {1,3} ticks seen in the air, peak z {2}' -f $name, $jump.Count, $peak)
    if ($jump.Count -lt 10) {
        Write-Host "FAIL: $name has no jump in it"
        $failed = $true
        continue
    }
    if (-not $reference) {
        $reference = $jump
        continue
    }
    $delay = Get-Delay $reference $jump
    $shared = @($jump.Keys | Where-Object { $null -ne $delay -and $reference.ContainsKey($_ - $delay) })
    $differ = @($shared | Where-Object { $jump[$_] -ne $reference[$_ - $delay] })
    foreach ($tick in $differ) {
        Write-Host "  tick $tick differs: $($jump[$tick]) against $($reference[$tick - $delay])"
    }
    $needed = if ($allTicks) { $reference.Count } else { 10 }
    if ($differ -or $shared.Count -lt $needed) {
        Write-Host "  FAIL: $($differ.Count) of $($shared.Count) shared ticks differ from the first jump, $needed are needed"
        $failed = $true
        continue
    }
    Write-Host "  same as the first jump on all $($shared.Count) ticks that both show"
}
if ($failed) { exit 1 }
Write-Host 'PASS'
exit 0
