#!/usr/bin/env pwsh
# SAR setup import: imports tests/fixtures/sar_import/game in a hidden run and
# checks console.log. Exit code 0 when every check holds.
#
#   pwsh tests/game/sar_import.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

# What it checks:
# SAR setup import: imports tests/fixtures/sar_import/game through
# p2sr_import_sar in a hidden run of scripts/game_test.ps1, then checks
# console.log:
# - the scroll bind's SAR function became Jump: "mwheelup" reads +jump, and a
#   press of J (the same bind, posted to the game's window) jumps (a frame
#   line with seen=0x2);
# - the self-flipping walk alias on K became a toggle of Slow walk: a press of
#   K switches the row on (cl_forwardspeed drops to the slow speed), a second
#   one off (back to the speed before);
# - a cfg binding J to its SAR bind again (as autoexec does at every start)
#   is outdone: the client binds J back to the import's;
# - Undo puts J's bind back as it was.

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$fixture = (Join-Path $repo 'tests/fixtures/sar_import/game') -replace '\\', '/'

$data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-data-sar-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Force -Path $data | Out-Null
$script = Join-Path $data 'sar_import.cfg'

# the script for the game: import, try the binds, keep, undo.
$lines = @(
    'p2sr_wait 30'
    'p2sr_mode practice'
    'map sp_a1_intro3'
    'p2sr_wait_event level_start 180'
    'p2sr_wait 60'
    'bind j "echo stock-j"'
    'echo MARK plan'
    "p2sr_import_sar plan `"$fixture`""
    'echo MARK apply'
    "p2sr_import_sar apply `"$fixture`""
    'p2sr_wait 10'
    'echo MARK binds'
    'bind mwheelup'
    'bind j'
    'bind k'
    'echo MARK jump'
    'p2sr_debug_events 2'
    'p2sr_test_key j'
    'p2sr_wait 30'
    'p2sr_debug_events 0'
    'echo MARK walk'
    'cl_forwardspeed'
    'p2sr_test_key k'
    'p2sr_wait 30'
    'echo MARK walk on'
    'cl_forwardspeed'
    'p2sr_test_key k'
    'p2sr_wait 30'
    'echo MARK walk off'
    'cl_forwardspeed'
    'echo MARK keep'
    'bind j +scroll'
    'p2sr_import_sar keep'
    'bind j'
    'echo MARK undo'
    'p2sr_import_sar undo'
    'p2sr_wait 10'
    'bind j'
    'echo MARK end'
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
if (Test-Path -LiteralPath $console) {
    $log = @(Get-Content -LiteralPath $console -Encoding UTF8 | ForEach-Object { $_.Trim() })
}

Remove-Item -Recurse -Force -LiteralPath $data -ErrorAction Continue

# the lines between two markers.
function Get-Between([string]$From, [string]$To) {
    $at = [array]::IndexOf($log, $From)
    $end = [array]::IndexOf($log, $To)
    if ($at -lt 0 -or $end -le $at) { return '' }
    return ($log[($at + 1)..($end - 1)] -join "`n")
}

$binds = Get-Between 'MARK binds' 'MARK jump'
$jump = Get-Between 'MARK jump' 'MARK walk'
$walk = Get-Between 'MARK walk' 'MARK walk on'
$on = Get-Between 'MARK walk on' 'MARK walk off'
$off = Get-Between 'MARK walk off' 'MARK keep'
$keep = Get-Between 'MARK keep' 'MARK undo'
$undo = Get-Between 'MARK undo' 'MARK end'

# cl_forwardspeed's value as the game prints it.
function Get-Speed([string]$Text) {
    if ($Text -match '"cl_forwardspeed" = "([0-9.]+)"') { return $Matches[1] }
    return $null
}

$walkSpeed = Get-Speed $walk
$onSpeed = Get-Speed $on
$offSpeed = Get-Speed $off
$checks = [ordered]@{
    'the import applied' = (Get-Between 'MARK apply' 'MARK binds') -match 'sar import: applied'
    'the scroll wheel jumps' = $binds -match '"mwheelup" = "\+jump"'
    'J jumps through the same bind' = $jump -match 'seen=0x[0-9a-f]*[2367abef]\b'
    'K toggles Slow walk on (the forward speed drops)' = $walkSpeed -and
        $onSpeed -and
        [double]$onSpeed -lt [double]$walkSpeed
    'and off again (the speed is back)' = $offSpeed -and $offSpeed -eq $walkSpeed
    'a cfg binding J again is outdone: J jumps again' = $keep -match 'kept 1 imported binds' -and
        $keep -match '"j" = "\+jump"'
    'Undo puts J back' = $undo -match '"j" = "echo stock-j"'
    'the game test passed' = ($output | Select-Object -Last 1) -eq 'PASS'
}

$failed = $false
foreach ($check in $checks.GetEnumerator()) {
    Write-Host ('{0}: {1}' -f ($(if ($check.Value) { 'ok' } else { 'FAIL' })), $check.Key)
    $failed = $failed -or -not $check.Value
}

if ($failed) {
    Write-Host "plan, apply, binds:`n$(Get-Between 'MARK plan' 'MARK jump')"
    Write-Host "jump: $($jump.Substring(0, [Math]::Min(1500, $jump.Length)))"
    Write-Host "walk:`n$walk`n$on`n$off`nkeep:`n$keep`nundo:`n$undo"
    exit 1
}

exit 0
