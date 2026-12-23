#!/usr/bin/env pwsh
# run_mode_readouts: runs tests/game/run_mode_readouts.cfg through scripts/game_test.ps1 and checks its console.log:
# the logs of live gameplay print in practice, end with the switch to Run mode like the forced pacing, and print there
# again only because this is a test launch, which the badge calls not legal. Exit code 0 when every check holds.
#
#   pwsh tests/game/run_mode_readouts.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$folder = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-run-mode-readouts-' + [guid]::NewGuid().ToString('N'))

$failed = $false
function Test-Check([string]$name, [bool]$ok, [string]$detail) {
    if ($ok) { Write-Host "ok: $name" } else { Write-Host "FAIL: $name ($detail)"; $script:failed = $true }
}

try {
    $arguments = @{ Script = (Join-Path $PSScriptRoot 'run_mode_readouts.cfg'); DataFolder = $folder }
    if ($Build) { $arguments.Build = $Build }
    if ($Game) { $arguments.Game = $Game }
    & (Join-Path $repo 'scripts/game_test.ps1') @arguments | Out-Null
    Test-Check 'the game test passed' ($LASTEXITCODE -eq 0) "exit code $LASTEXITCODE"

    # the log's lines after each marker the script echoed.
    $parts = @{}
    $part = ''
    foreach ($line in Get-Content -LiteralPath (Join-Path $folder 'logs/console.log') -Encoding UTF8) {
        if ($line -match '^MARK (\w+)') { $part = $Matches[1]; $parts[$part] = @() }
        elseif ($part) { $parts[$part] += $line }
    }

    $frames = '\[p2sr\] event frame '
    $traces = '\[p2sr\] pause_trace '
    $practice = @($parts.practice)
    $last = [array]::FindLastIndex([string[]]$practice, [Predicate[string]] { $args[0] -match "$frames|$traces" })
    $off = [array]::FindIndex([string[]]$practice, [Predicate[string]] { $args[0] -match 'run mode: what development commands left on is off' })

    Test-Check 'practice: both logs print' (
        @($practice -match $frames).Count -gt 10 -and @($practice -match $traces).Count -gt 10
    ) "$(@($practice -match $frames).Count) and $(@($practice -match $traces).Count) lines"
    Test-Check 'the click on Run ends both' ($off -ge 0 -and $last -lt $off) "last line $last, off at $off"
    Test-Check 'run mode: neither prints' (
        @($parts.run -match "$frames|$traces").Count -eq 0
    ) "$(@($parts.run -match "$frames|$traces").Count) lines"

    Test-Check 'the forced pacing ends too, and has marked the run' (
        @($practice -match 'pacing forced to 10\.000 ms').Count -eq 1 -and
        @($parts.run -match 'pacing forced to 0\.000 ms').Count -eq 1 -and
        @($parts.run -match 'A development command was used').Count -eq 1
    ) "$($parts.run -match 'forced|development command')"

    Test-Check 'a test launch prints in run mode when asked' (
        @($parts.again -match $frames).Count -gt 0 -and @($parts.places -match 'player 0 known 1 at').Count -eq 1
    ) "$($parts.places)"
    Test-Check 'a drive is refused, and says no place' (
        @($parts.drive -match 'p2sr_debug_drive is a development command').Count -eq 1 -and
        @($parts.drive -match ' known \d at ').Count -eq 0
    ) "$($parts.drive)"
    Test-Check 'the badge calls a test launch not legal' (@($parts.end -match 'not legal').Count -ge 1) "$($parts.end)"
} finally {
    Remove-Item -LiteralPath $folder -Recurse -Force -ErrorAction SilentlyContinue
}

if ($failed) { Write-Host 'FAIL'; exit 1 }
Write-Host 'PASS'
