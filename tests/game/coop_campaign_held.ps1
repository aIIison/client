#!/usr/bin/env pwsh
# Who the game holds: runs tests/game/coop_campaign_held.cfg through
# scripts/game_test.ps1, hidden, then checks the run's console.log. After each
# "[held]" line both robots have to be there, and held or free as
# docs/re/coop_campaign.md ("What holds a player") says; Calibration's two
# teleport_start triggers are off during its intro and on after it.
# Exit code 0 when every check passed.
#
#   pwsh tests/game/coop_campaign_held.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/test_checks.ps1')

# what each part of the script has to print: blue's and orange's hold, and what m_bDisabled is where it is read.
$parts = @(
    @{ Name = 'hub free'; Held = '0 0' }
    @{ Name = 'hub blue'; Held = '1 0' }
    @{ Name = 'hub orange'; Held = '0 1' }
    @{ Name = 'hub free again'; Held = '0 0' }
    @{ Name = 'intro'; Held = '0 0'; Disabled = '1 1' }
    @{ Name = 'intro over'; Held = '0 0'; Disabled = '0 0' }
    @{ Name = 'exit'; Held = '1 1' }
    @{ Name = 'exit movie'; Held = '0 0' }
)

# the log's lines from a part's "[held]" line up to the next one.
function Get-Part([string[]]$Lines, [string]$Name) {
    $inside = $false
    foreach ($line in $Lines) {
        if ($line -match '^\[held\] ') { $inside = $line.Trim() -eq "[held] $Name" }
        elseif ($inside) { $line }
    }
}

# -- the run --

$data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-data-' + [guid]::NewGuid().ToString('N'))
$arguments = @{
    Script = (Join-Path $PSScriptRoot 'coop_campaign_held.cfg')
    DataFolder = $data
    TimeoutSeconds = 300
}
if ($Build) { $arguments.Build = $Build }
if ($Game) { $arguments.Game = $Game }
$output = & (Join-Path $repo 'scripts/game_test.ps1') @arguments 6>&1 | ForEach-Object { "$_" }
$passed = $LASTEXITCODE -eq 0
$output | ForEach-Object { Write-Host $_ }

$failed = $false
Test-Reading 'the game test ran to its end' $passed "user data in $data"

# -- the lines of p2sr_debug_drive and p2sr_debug_entity_field --

$console = Join-Path $data 'logs/console.log'
$lines = if (Test-Path -LiteralPath $console) { @(Get-Content -LiteralPath $console -Encoding UTF8) } else { @() }

foreach ($part in $parts) {
    $read = @(Get-Part $lines $part.Name)

    # a robot that isn't there reads as free, which would show nothing.
    $held = (Get-Matches $read 'p2sr_debug_drive: player \d known 1 .* held (\d)') -join ' '
    Test-Reading "$($part.Name): blue and orange held $($part.Held)" ($held -eq $part.Held) "read: $held"

    if ($part.Disabled) {
        $disabled = (Get-Matches $read 'teleport_start \(.*\) m_bDisabled = (-?\d+)') -join ' '
        Test-Reading "$($part.Name): teleport_start's m_bDisabled $($part.Disabled)" (
            $disabled -eq $part.Disabled
        ) "read: $disabled"
    }
}

$missing = @($lines | Where-Object { $_ -match "player's flags or view entity field wasn't found" })
Test-Reading 'both fields were found' ($lines.Count -gt 0 -and $missing.Count -eq 0) "$($missing.Count) problems"

Write-Host "$(if ($failed) { 'FAIL' } else { 'PASS' }) (user data kept in $data)"
exit $(if ($failed) { 1 } else { 0 })
