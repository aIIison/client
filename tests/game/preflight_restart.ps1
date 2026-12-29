#!/usr/bin/env pwsh
# preflight_restart: runs tests/game/preflight_restart.cfg through
# scripts/game_test.ps1 and checks its console.log: with "Cheats were on" on
# the attempt, from Practice or typed, the restart went straight into a new
# attempt without the mark; with sv_cheats still on the check held it.
# Exit code 0 when every check holds.
#
#   pwsh tests/game/preflight_restart.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$folder = Join-Path (
    [IO.Path]::GetTempPath()
) (
    "p2sr-test-preflight-restart-" + [guid]::NewGuid().ToString('N').Substring(0, 8)
)
$arguments = @{ Script = (Join-Path $PSScriptRoot 'preflight_restart.cfg'); DataFolder = $folder }
if ($Build) { $arguments.Build = $Build }
if ($Game) { $arguments.Game = $Game }
& (Join-Path $repo 'scripts/game_test.ps1') @arguments | Out-Null
$passed = $LASTEXITCODE -eq 0

$console = Join-Path $folder 'logs/console.log'
$lines = if (Test-Path -LiteralPath $console) { @(Get-Content -LiteralPath $console -Encoding UTF8) } else { @() }
$lines |
    Where-Object { $_ -match 'pre-run check|^\[p2sr\]   |ui probe   clicked|^"sv_cheats"' } |
    ForEach-Object { Write-Host $_ }

# each p2sr_preflight prints a heading, then one indented line per line of the check.
$reports = @()
for ($index = 0; $index -lt $lines.Count; $index++) {
    if ($lines[$index] -match '^\[p2sr\] pre-run check: (.*)$') {
        $report = @($Matches[1])
        for ($next = $index + 1; $next -lt $lines.Count -and $lines[$next] -match '^\[p2sr\]   (\S.*)$'; $next++) {
            $report += $Matches[1]
        }
        $reports += , $report
    }
}

function Test-Report($Report, [string]$Heading, [string]$Line) {
    # Line: the one cheats line the report has; empty: none.
    $cheats = @($Report | Where-Object { $_ -match '^Cheats ' })
    $Report[0] -match $Heading -and
        $(if ($Line) { $cheats.Count -eq 1 -and $cheats[0] -match $Line } else { $cheats.Count -eq 0 })
}

$values = @(
    $lines |
        Where-Object { $_ -match '^"sv_cheats" = "(\d)"' } |
        ForEach-Object { $_ -replace '^"sv_cheats" = "(\d)".*$', '$1' }
)
$checks = @(
    @{ Name = 'the game test passed'; Ok = $passed },
    @{ Name = 'sv_cheats on in Practice, off after Run and in the new attempt'; Ok = ($values -join '') -eq '100' },
    @{ Name = 'six reports'; Ok = $reports.Count -eq 6 }
)
if ($reports.Count -eq 6) {
    $checks += @{
        Name = 'Practice left its mark on the attempt'; Ok = Test-Report $reports[0] ', closed$' '^Cheats were on'
    }
    $checks += @{
        Name = 'the restart went through, into an attempt without it'; Ok = Test-Report $reports[1] ', closed$' ''
    }
    $checks += @{ Name = 'typed on and off: marked'; Ok = Test-Report $reports[2] ', closed$' '^Cheats were on' }
    $checks += @{ Name = 'and restarted without it'; Ok = Test-Report $reports[3] ', closed$' '' }
    $checks += @{
        Name = 'still on: the check held the restart'
        Ok = Test-Report $reports[4] 'a start waits, open$' '^Cheats are on'
    }
    $checks += @{
        Name = 'Play anyway: a new attempt with cheats on'; Ok = Test-Report $reports[5] ', closed$' '^Cheats are on'
    }
}

$failures = 0
foreach ($check in $checks) {
    Write-Host "$(if ($check.Ok) { 'ok  ' } else { 'FAIL' }) $($check.Name)"
    if (-not $check.Ok) { $failures++ }
}

Remove-Item -LiteralPath $folder -Recurse -Force -ErrorAction Continue
if ($failures) { exit 1 }
Write-Host 'PASS'
exit 0
