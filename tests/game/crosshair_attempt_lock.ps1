#!/usr/bin/env pwsh
# The crosshair and portal indicator stay fixed for a Run mode attempt:
# runs tests/game/crosshair_attempt_lock.cfg through
# scripts/game_test.ps1 with its own throwaway user data, where the custom
# crosshair is at size 6 and the custom portal indicator on, then reads the
# run's two demos with demo_validator --report: Wakeup's values by place
# (size 18, indicator off) never apply in the attempt, so both demos record
# size 6 and the indicator on, and neither records a value by place. Between
# the maps the rows stay locked; after the attempt they are free. Exit code
# 0 when every check passed.
#
#   pwsh tests/game/crosshair_attempt_lock.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
if (-not $Build) {
    $Build = if ($IsLinux) { Join-Path $repo 'build/linux-x86' } else { Join-Path $repo 'build/vs2022-x86/Release' }
}

$data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-data-crosshair-attempt-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Force -Path $data | Out-Null
[IO.File]::WriteAllText(
    (
        Join-Path $data 'settings.ini'
    ), "version = 3`nfeature_custom_crosshair = on`nfeature_custom_quickhud = on`ncrosshair_size = 6`n"
)

$arguments = @{ Script = (Join-Path $PSScriptRoot 'crosshair_attempt_lock.cfg'); DataFolder = $data; Build = $Build }
if ($Game) { $arguments.Game = $Game }
$output = & (Join-Path $repo 'scripts/game_test.ps1') @arguments 6>&1 | ForEach-Object { "$_" }
$output | ForEach-Object { Write-Host $_ }
$passed = $LASTEXITCODE -eq 0
$log = @(Get-Content -LiteralPath (Join-Path $data 'logs/console.log') -Encoding UTF8 | ForEach-Object { $_.Trim() })

$failed = $false
function Test-Check([string]$name, [bool]$ok, [string]$detail) {
    if ($ok) { Write-Host "ok: $name ($detail)" } else { Write-Host "FAIL: $name ($detail)"; $script:failed = $true }
}
function Get-Between([string]$From, [string]$To) {
    $at = [array]::IndexOf($log, $From)
    $end = [array]::IndexOf($log, $To)
    if ($at -lt 0 -or $end -le $at) { return '' }
    return ($log[($at + 1)..($end - 1)] -join "`n")
}

Test-Check 'the game test passed' $passed 'game_test.ps1'
$between = Get-Between 'MARK between maps' 'MARK wakeup'
Test-Check 'the rows stay locked between the maps' ($between -match 'Locked for the Run mode attempt') $between
$wakeup = Get-Between 'MARK wakeup' 'MARK wakeup end'
Test-Check 'Wakeup''s size doesn''t hold in the attempt' (
    $wakeup -match 'by place: crosshair_size is 6, .*: 18; here: its own value'
) $wakeup
Test-Check 'nor its portal indicator' (
    $wakeup -match 'here: its own value' -and $wakeup -match '\bcustom_quickhud\s+1\b'
) $wakeup
$after = Get-Between 'MARK after the attempt' 'MARK end'
Test-Check 'the rows are free after the attempt' (
    $after -match 'by place: feature_custom_quickhud is On, no places'
) $after

$validator = Join-Path $Build $(if ($IsLinux) { 'demo_validator' } else { 'demo_validator.exe' })
$folder = @(Get-ChildItem -LiteralPath (Join-Path $data 'demos/fullgame/sp') -Directory -ErrorAction SilentlyContinue) |
    Select-Object -First 1
function Get-Report([string]$name) {
    $path = if ($folder) { Join-Path $folder.FullName $name } else { $name }
    @(& $validator --allow-development --report $path | ForEach-Object { "$_" })
}
$first = Get-Report '01_sp_a1_intro1.dem'
$second = Get-Report '02_sp_a1_wakeup.dem'
$shown = 'PASS|FAIL|crosshair|quickhud|by place'
Write-Host "--- 01_sp_a1_intro1.dem`n$(($first | Where-Object { $_ -match $shown }) -join "`n")`n--- 02_sp_a1_wakeup.dem`n$(($second | Where-Object { $_ -match $shown }) -join "`n")"
Test-Check 'both demos pass' (
    $first[0] -match ': PASS$' -and $second[0] -match ': PASS$'
) "$($first[0]) | $($second[0])"
$firstSize = @($first | Where-Object { $_ -match 'crosshair_size' })
$secondSize = @($second | Where-Object { $_ -match 'crosshair_size' })
Test-Check 'both demos record size 6' (
    $firstSize.Count -gt 0 -and
        ($firstSize -join ' ') -match 'crosshair_size\D+6\b' -and
        ($secondSize -join ' ') -match 'crosshair_size\D+6\b' -and
        ($secondSize -join ' ') -notmatch '18'
) (
    ($firstSize + $secondSize) -join ' | '
)
Test-Check 'neither records a value by place' (
    @($first + $second | Where-Object { $_ -match 'by place:' }).Count -eq 0
) 'by place lines'

Remove-Item -LiteralPath $data -Recurse -Force -ErrorAction Continue
if ($failed) { exit 1 }
Write-Host 'PASS'
