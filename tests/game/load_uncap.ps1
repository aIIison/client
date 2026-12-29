#!/usr/bin/env pwsh
# load_uncap: runs tests/game/load_uncap.cfg through scripts/game_test.ps1
# and checks what it printed to the game's console.log: fps_max is 0 on some
# frame of every load the row is on for and never with the row off, and the
# player's exact value is back after every load, however it ended.
# Exit code 0 when every case holds.
#
#   pwsh tests/game/load_uncap.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)

$arguments = @{ Script = (Join-Path $PSScriptRoot 'load_uncap.cfg'); KeepData = $true; TimeoutSeconds = 400 }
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
$console = Join-Path $kept.Groups[1].Value.Trim() 'logs/console.log'
if (-not (Test-Path -LiteralPath $console)) {
    Write-Host "FAIL: no console.log at $console"
    exit 1
}

# every "[uncap] <case> <value>" marker with the fps_max values printed after it.
$cases = [Collections.Generic.List[object]]::new()
foreach ($line in Get-Content -LiteralPath $console) {
    $marker = [regex]::Match($line, '^\[uncap\] (\S+) (\S+)')
    if ($marker.Success) {
        $cases.Add(
            [pscustomobject]@{
                Name = $marker.Groups[1].Value
                Value = $marker.Groups[2].Value
                Printed = [Collections.Generic.List[string]]::new()
            }
        )
        continue
    }
    $printed = [regex]::Match($line, '^"fps_max" = "([^"]*)"')
    if ($printed.Success -and $cases.Count) { $cases[$cases.Count - 1].Printed.Add($printed.Groups[1].Value) }
}

$failed = $false
$lifting = @('changelevel', 'save', 'writeconfig', 'restart')
foreach ($case in $cases) {
    $label = "$($case.Name) $($case.Value)"
    $ok = switch ($case.Name) {
        { $_ -in $lifting } { $case.Printed -contains '0' }
        'off' { $case.Printed.Count -gt 0 -and $case.Printed -notcontains '0' }
        'disconnect' { $true }
        default { $case.Printed.Count -gt 0 -and $case.Printed[0] -eq $case.Value }
    }
    Write-Host ("{0,-20} printed {1}: {2}" -f $label, ($case.Printed -join ', '), $(if ($ok) { 'ok' } else { 'FAIL' }))
    if (-not $ok) { $failed = $true }
}

$expected = 13
if ($cases.Count -ne $expected) {
    Write-Host "FAIL: expected $expected cases in console.log, found $($cases.Count)"
    $failed = $true
}
if ($failed) { exit 1 }
Write-Host 'PASS'
exit 0
