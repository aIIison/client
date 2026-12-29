#!/usr/bin/env pwsh
# A demo says what happened in its level: runs tests/game/demo_gameplay.cfg through scripts/game_test.ps1, then reads its
# two demos with demo_validator. Exit code 0 when every check passed.
#
#   pwsh tests/game/demo_gameplay.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/test_checks.ps1')
. (Join-Path $repo 'scripts/lib/game_process.ps1')

if (-not $Build) { $Build = Get-BuildFolder }
$arguments = @{ Script = (Join-Path $PSScriptRoot 'demo_gameplay.cfg'); KeepData = $true; TimeoutSeconds = 420; Build = $Build }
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

function Read-Report([string]$Name) {
    $validator = Get-ChildItem -LiteralPath $Build -Filter 'demo_validator*' -File | Select-Object -First 1
    $demo = Join-Path $folder "recorded/$Name.dem"
    @(& $validator.FullName --report $demo) | ForEach-Object { "$_".Trim() -replace '^report: ', '' }
}

function Test-Line([string]$Name, [string[]]$Lines, [string]$Pattern) {
    $found = @($Lines | Where-Object { $_ -match $Pattern })
    Test-Reading $Name ($found.Count -gt 0) ($found | Select-Object -First 3) -join ' | '
}

# the portals.
$lines = Read-Report 'gameplay_portals'
$portals = @($lines | Where-Object { $_ -match ': portal at tick ' })
$portals | ForEach-Object { Write-Host "  $_" }
Test-Line 'the host sees it all' $lines '^gameplay: the host, entity inputs seen, portals seen, crouch fly seen; \d+ entity inputs$'
Test-Line 'the first player''s blue portal' $portals 'blue portal of slot 0, placed by a shot'
Test-Line 'the first player''s orange portal' $portals 'orange portal of slot 0, placed by a shot'
Test-Line 'the second player''s portal' $portals 'portal of slot 1, placed by a shot'
Test-Line 'the panel''s portal moves' $portals 'blue portal of slot 0, moved without a shot'
Test-Line 'the game fizzles it' $portals 'blue portal of slot 0, gone'
Test-Line 'an input fizzles the second player''s' $portals 'portal of slot 1, gone'
Test-Line 'the console''s input is the first player''s' $lines 'open_fling_panel \(logic_relay\) got Trigger .*, set off by slot 0$'
Test-Line 'the level''s inputs have no player' $lines ', set off by the level, no player$'
Test-Line 'neither player crouch flies' $lines 'crouch fly at tick \d+: slot 1, not active$'
Test-Line 'the slot''s serial' $lines 'entity serial after tick \d+: slot 295 has serial 16384, as asked for$'

# where the game's own script says the panel's portal came to rest.
$console = Get-Content -LiteralPath (Join-Path $folder 'logs/console.log') -Encoding UTF8
$said = $console | ForEach-Object { [regex]::Match($_, '^\[gameplay\] panel portal at .*\(([-\d.]+), ([-\d.]+), ([-\d.]+)') } | Where-Object Success | Select-Object -Last 1
$moved = $portals | ForEach-Object { [regex]::Match($_, 'moved without a shot at ([-\d.]+) ([-\d.]+) ([-\d.]+);') } | Where-Object Success | Select-Object -Last 1
$near = $said -and $moved
foreach ($axis in 1..3) { $near = $near -and [Math]::Abs([double]$said.Groups[$axis].Value - [double]$moved.Groups[$axis].Value) -lt 0.1 }
Test-Reading 'it came to rest where the game says' $near "$($said.Value) / $($moved.Value)"

# the finish.
$lines = Read-Report 'gameplay_finish'
Test-Line 'the first player ended the run' $lines 'challenge finish at tick \d+: by slot 0; the client saw the end flags$'
$finish = [array]::FindIndex([string[]]$lines, [Predicate[string]] { $args[0] -match 'challenge finish at tick' })
$timer = [array]::FindIndex([string[]]$lines, [Predicate[string]] { $args[0] -match 'timer finish ' })
Test-Reading 'before the timer''s finish' ($finish -ge 0 -and $timer -gt $finish) "lines $finish and $timer"

if ($failed) { exit 1 }
Remove-Item -LiteralPath $folder -Recurse -Force
Write-Host 'PASS'
exit 0
