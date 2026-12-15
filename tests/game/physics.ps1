#!/usr/bin/env pwsh
# physics (#580): runs tests/game/physics.cfg through scripts/game_test.ps1 and
# compares the three jumps tick by tick: from the tick the player leaves the
# ground, the height and vertical speed on each tick must be the same with
# every performance fix on as with them off. Exit code 0 when they are.
#
#   pwsh tests/game/physics.ps1
#   pwsh tests/game/physics.ps1 -Folder <a kept user data folder>   (only the report)
param(
    [string]$Build = '',
    [string]$Game = '',
    [string]$Folder = '',
    # start the game with -p2sr_latency_vendor (Reflex or Anti-Lag 2, #1177)
    [switch]$LatencyVendor
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)

if (-not $Folder) {
    $arguments = @{ Script = (Join-Path $PSScriptRoot 'physics.cfg'); KeepData = $true; TimeoutSeconds = 300 }
    if ($LatencyVendor) { $arguments.ExtraArguments = @('-p2sr_latency_vendor') }
    if ($Build) { $arguments.Build = $Build }
    if ($Game) { $arguments.Game = $Game }
    $output = & (Join-Path $repo 'scripts/game_test.ps1') @arguments 6>&1 | ForEach-Object { "$_" }
    $output | ForEach-Object { Write-Host $_ }
    if ($LASTEXITCODE -ne 0) {
        Write-Host 'FAIL: the game test itself failed'
        exit 1
    }
    $kept = $output | ForEach-Object { [regex]::Match($_, 'user data kept in (.+)$') } | Where-Object Success | Select-Object -Last 1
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
    $frame = [regex]::Match($line, 'event frame frame=\d+ .* tick=(\d+) pos=\S+ \S+ (\S+) vel=\S+ \S+ (\S+) .* ground=(\d)')
    if ($frame.Success -and $name) {
        $jumps[$name][[long]$frame.Groups[1].Value] = '{0} {1} {2}' -f $frame.Groups[2].Value, $frame.Groups[3].Value, $frame.Groups[4].Value
    }
}

# from the first airborne tick on, the ticks of the jump until it lands again.
function Get-Jump($ticks) {
    $sequence = [Collections.Generic.List[string]]::new()
    $airborne = $false
    foreach ($tick in $ticks.Keys) {
        $state = $ticks[$tick]
        $grounded = $state.EndsWith(' 1')
        if (-not $airborne -and -not $grounded) { $airborne = $true }
        if (-not $airborne) { continue }
        $sequence.Add($state)
        if ($grounded) { break }
    }
    return , $sequence
}

$failed = $false
$reference = $null
foreach ($jump in $jumps.Keys) {
    $sequence = Get-Jump $jumps[$jump]
    $peak = ($sequence | ForEach-Object { [double]($_.Split(' ')[0]) } | Measure-Object -Maximum).Maximum
    Write-Host ('{0,-8} {1,3} ticks in the air, peak z {2}' -f $jump, $sequence.Count, $peak)
    if ($sequence.Count -lt 10) {
        Write-Host "FAIL: $jump has no jump in it"
        $failed = $true
        continue
    }
    if (-not $reference) {
        $reference = $sequence
        continue
    }
    $same = $sequence.Count -eq $reference.Count
    for ($index = 0; $same -and $index -lt $sequence.Count; ++$index) {
        if ($sequence[$index] -ne $reference[$index]) {
            Write-Host "  tick $index differs: $($sequence[$index]) against $($reference[$index])"
            $same = $false
        }
    }
    if (-not $same) { $failed = $true }
    Write-Host ('  {0}' -f $(if ($same) { 'same on every tick as the first jump' } else { 'FAIL: differs from the first jump' }))
}
if ($failed) { exit 1 }
Write-Host 'PASS'
exit 0
