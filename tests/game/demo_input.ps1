#!/usr/bin/env pwsh
# A demo says what the player and the client did: runs tests/game/demo_input.cfg through scripts/game_test.ps1, then reads
# its demos with demo_validator. Exit code 0 when every check passed.
#
#   pwsh tests/game/demo_input.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/test_checks.ps1')
. (Join-Path $repo 'scripts/lib/game_process.ps1')

if (-not $Build) { $Build = Get-BuildFolder }
$arguments = @{ Script = (Join-Path $PSScriptRoot 'demo_input.cfg'); KeepData = $true; TimeoutSeconds = 420; Build = $Build }
if ($Game) { $arguments.Game = $Game }
$output = & (Join-Path $repo 'scripts/game_test.ps1') @arguments 6>&1 | ForEach-Object { "$_" }
$output | ForEach-Object { Write-Host $_ }
$passed = $LASTEXITCODE -eq 0

$kept = $output |
    ForEach-Object { [regex]::Match($_, 'user data kept in (.+)$') } |
    Where-Object Success |
    Select-Object -Last 1
$folder = $kept.Groups[1].Value.Trim()

$failed = $false
Test-Check 'the game test' $passed 'see above'
$validator = (Get-ChildItem -LiteralPath $Build -Filter 'demo_validator*' -File | Select-Object -First 1).FullName

function Read-Report([string]$Name) {
    $lines = @(Get-DemoReport $validator (Join-Path $folder "recorded/$Name.dem")) | ForEach-Object { $_.Trim() -replace '^report: ', '' }
    $about = @($lines | Where-Object { $_ -match ': (command|custom action|buttons|history|commands) |^commands: ' })
    Write-Host "  ${Name}:"
    $about | ForEach-Object { Write-Host "    $_" }
    Test-Check "$Name has nothing private" (-not ($lines -match 'PLACEHOLDER')) 'PLACEHOLDER is in it'
    $lines
}

function Test-Line([string]$Name, [string[]]$Lines, [string]$Pattern) {
    $found = @($Lines | Where-Object { $_ -match $Pattern })
    Test-Reading $Name ($found.Count -gt 0) (($found | Select-Object -First 1) -join '')
}

# the recording's first file has the level's history, in order and with its moments.
$lines = Read-Report 'input_recording'
Test-Line 'all of it is seen' $lines '^commands: seen, with the refused ones; \d+ commands$'
Test-Line 'it begins with the load' $lines '^held, .*: history begins as the level before it ended, buttons held: '
Test-Line 'the value of the setup' $lines '^held, .*: command cl_showpos 1 from the client: applied, now 1$'
Test-Line 'the value put back' $lines '^held, .*: command cl_showpos 0 from the client: applied, now 0$'
Test-Line 'the frame cap that the client lifts for the load' $lines '^held, .*: command fps_max 0 from the client: applied, now 0$'
Test-Line 'a bind by its name' $lines ': command bind \[the rest left out\] from the client: asked$'
Test-Check 'nothing of the level before' (-not ($lines -match 'command crosshair')) 'crosshair is in it'
$set = [array]::FindIndex([string[]]$lines, [Predicate[string]] { $args[0] -match 'command cl_showpos 1 ' })
$back = [array]::FindIndex([string[]]$lines, [Predicate[string]] { $args[0] -match 'command cl_showpos 0 ' })
$start = [array]::FindIndex([string[]]$lines, [Predicate[string]] { $args[0] -match '^start, tick -?\d+: (mode|timestamp|client) ' })
Test-Reading 'before what the file starts with' ($set -ge 0 -and $back -gt $set -and $start -gt $back) "lines $set, $back and $start"

# its keys and its custom action.
Test-Line 'the first button of a key' $lines '^tick \d+: command \+duck from key k: asked$'
Test-Line 'the second one' $lines '^tick \d+: command \+remote_view \d+ from key k: asked$'
Test-Line 'the game lets go of the first' $lines '^tick \d+: command -duck from key k: asked$'
Test-Line 'the client lets go of the second' $lines '^tick \d+: command -remote_view \d+ from the client.s release for key k: asked$'
Test-Line 'the custom action' $lines '^tick \d+: custom action 1 ran, .*: key n does \+jump$'
Test-Line 'the button it holds' $lines '^tick \d+: command \+jump \d+ from custom action 1: asked$'
Test-Line 'its end' $lines '^tick \d+: custom action 1 ended'
Test-Line 'what is held at the end' $lines ': buttons held: .*\+attack'

# the file after the load goes on without a history.
$lines = Read-Report 'input_recording_2'
Test-Check 'no history in a further file' (-not ($lines -match ': history begins')) 'it has one'
Test-Line 'still held after the load' $lines '^start, .*: buttons held: .*\+attack'
Test-Line 'let go in the next level' $lines ': command -attack from the client: asked$'

# the later recording of that level has what the first one saw.
$lines = Read-Report 'input_later'
Test-Line 'the later recording''s history' $lines '^held, .*: command -attack from the client: asked$'

$lines = Read-Report 'input_refused'
Test-Line 'a refused cheat' $lines ': command noclip from the client: blocked \(a cheat, and sv_cheats is 0\)$'

if ($failed) { Write-Host "the demos are in $folder"; exit 1 }
Remove-Item -LiteralPath $folder -Recurse -Force
Write-Host 'PASS'
exit 0
