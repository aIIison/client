#!/usr/bin/env pwsh
# Load rules (#1245): in a hidden run of scripts/game_test.ps1, a rule sets
# fps_max to 30 on Portal Gun (sp_a1_intro3); console.log must show
# - fps_max at 30 once that map has loaded;
# - fps_max back at its value from before (120) on the next map, and the
#   rule holding nothing there.
# Exit code 0 when every check holds.
#
#   pwsh tests/game/load_rules.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)

$data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-data-load-rules-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Force -Path $data | Out-Null
$script = Join-Path $data 'load_rules.cfg'
$lines = @(
    'p2sr_wait 30'
    'fps_max 120'
    'p2sr_load_rule clear'
    'p2sr_load_rule add sp_a1_intro3 option fps_max 30'
    'map sp_a1_intro3'
    'p2sr_wait_event level_start 180'
    'p2sr_wait 30'
    'echo MARK rule map'
    'fps_max'
    'p2sr_load_rule list'
    'map sp_a1_intro4'
    'p2sr_wait_event level_start 180'
    'p2sr_wait 30'
    'echo MARK next map'
    'fps_max'
    'p2sr_load_rule list'
    'echo MARK end'
    'p2sr_load_rule clear'
    'p2sr_pass'
)
[IO.File]::WriteAllText($script, ($lines -join "`n") + "`n")

$arguments = @{ Script = $script; DataFolder = $data; TimeoutSeconds = 420 }
if ($Build) { $arguments.Build = $Build }
if ($Game) { $arguments.Game = $Game }
$output = & (Join-Path $repo 'scripts/game_test.ps1') @arguments 6>&1 | ForEach-Object { "$_" }
$output | ForEach-Object { Write-Host $_ }
$console = Join-Path $data 'logs/console.log'
$log = @()
if (Test-Path -LiteralPath $console) { $log = @(Get-Content -LiteralPath $console -Encoding UTF8 | ForEach-Object { $_.Trim() }) }
Remove-Item -Recurse -Force -LiteralPath $data -ErrorAction SilentlyContinue

# the lines between two markers.
function Get-Between([string]$From, [string]$To) {
    $at = [array]::IndexOf($log, $From)
    $end = [array]::IndexOf($log, $To)
    if ($at -lt 0 -or $end -le $at) { return '' }
    return ($log[($at + 1)..($end - 1)] -join "`n")
}

$ruleMap = Get-Between 'MARK rule map' 'MARK next map'
$nextMap = Get-Between 'MARK next map' 'MARK end'
$checks = [ordered]@{
    'the rule sets fps_max 30 on its map' = $ruleMap -match '"fps_max" = "30"'
    'and holds it, to go back to 120' = $ruleMap -match 'load rules: holding fps_max, back to 120'
    'the next map puts fps_max back' = $nextMap -match '"fps_max" = "120"'
    'and the rule holds nothing there' = $nextMap -notmatch 'load rules: holding'
    'the game test passed' = ($output | Select-Object -Last 1) -eq 'PASS'
}

$failed = $false
foreach ($check in $checks.GetEnumerator()) {
    Write-Host ('{0}: {1}' -f ($(if ($check.Value) { 'ok' } else { 'FAIL' })), $check.Key)
    $failed = $failed -or -not $check.Value
}
if ($failed) {
    Write-Host "--- on the rule's map:`n$ruleMap`n--- on the next map:`n$nextMap"
}
exit $(if ($failed) { 1 } else { 0 })
