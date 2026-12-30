#!/usr/bin/env pwsh
# A demo says what the client's features were really doing (docs/verification.md, "What a demo says of each feature"):
# features, the HUD and the mode are switched during an attempt, and its demo has each change once, in its order. Runs
# tests/game/demo_states.cfg through scripts/game_test.ps1. Exit code 0 when every check passed.
#
#   pwsh tests/game/demo_states.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/test_checks.ps1')

$arguments = @{ Script = (Join-Path $PSScriptRoot 'demo_states.cfg'); KeepData = $true; TimeoutSeconds = 420 }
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
$lines = Get-Content -LiteralPath $console -Encoding UTF8

$failed = $false

# the words a state goes through, from the demo's start on.
function Get-Words([string]$state) {
    $lines |
        ForEach-Object { [regex]::Match($_, "^\[p2sr\]   .*: state $state = (\S+)") } |
        Where-Object Success |
        ForEach-Object { $_.Groups[1].Value }
}

function Test-Words([string]$state, [string]$expected) {
    $found = (Get-Words $state) -join ' '
    Test-Check "$state goes through $expected" ($found -eq $expected) $found
}

Test-Words 'frame_limiter' 'precise off precise'
Test-Words 'render_scale' 'full scaled full'
Test-Words 'noclip' 'blocked on blocked'
Test-Words 'trigger_view' 'off on blocked'
Test-Words 'dxvk_shaders' 'client_default'

# what the level before the recording left: whose loading screen it had.
$loads = $lines | Where-Object { $_ -match ': state loading_screen = on last_load=client ' }
Test-Check 'the last load had the client''s screen' (@($loads).Count -gt 0) ''

# a command that switches a row, with the row's name.
$toggles = $lines | Where-Object { $_ -match ': command p2sr_toggle feature_frame_limiter from ' }
Test-Check 'a toggle names its row' (@($toggles).Count -gt 0) ''

# the layout is another one in practice, and the HUD was off once.
$layouts = $lines |
    ForEach-Object { [regex]::Match($_, '^\[p2sr\]   .*: state hud_layout = (\S+ layout=\S+)') } |
    Where-Object Success |
    ForEach-Object { $_.Groups[1].Value }
Test-Check 'the HUD goes off and on, and to the practice layout and back' (
    ($layouts -join ', ') -match 'shown layout=cm, off layout=cm, .*shown layout=practice, .*shown layout=cm$'
) ($layouts -join ', ')

if ($failed) { exit 1 }
Write-Host 'PASS'
