#!/usr/bin/env pwsh
# preflight_start: runs tests/game/preflight_start.cfg through
# scripts/game_test.ps1 and checks its console.log: with sv_cheats on in Run
# mode, the challenge mode browser's Play brought up the pre-run check holding
# the start, with no map loaded, and Play anyway then started the chamber.
# Exit code 0 when every check holds.
#
#   pwsh tests/game/preflight_start.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$folder = Join-Path (
    [IO.Path]::GetTempPath()
) (
    "p2sr-test-preflight-start-" + [guid]::NewGuid().ToString('N').Substring(0, 8)
)
$arguments = @{ Script = (Join-Path $PSScriptRoot 'preflight_start.cfg'); DataFolder = $folder }
if ($Build) { $arguments.Build = $Build }
if ($Game) { $arguments.Game = $Game }
& (Join-Path $repo 'scripts/game_test.ps1') @arguments | Out-Null
$passed = $LASTEXITCODE -eq 0

$console = Join-Path $folder 'logs/console.log'
$lines = if (Test-Path -LiteralPath $console) { @(Get-Content -LiteralPath $console -Encoding UTF8) } else { @() }
$lines |
    Where-Object { $_ -match 'pre-run check|^\[p2sr\]   |ui probe   clicked|challenge mode browser|map_loaded' } |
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

$checks = @(
    @{ Name = 'the game test passed'; Ok = $passed },
    @{ Name = 'three reports'; Ok = $reports.Count -eq 3 }
)
if ($reports.Count -eq 3) {
    $checks += @{
        Name = 'cheats on, closed, nothing held'
        Ok = $reports[0][0] -match '^Run' -and $reports[0][0] -match ', closed$' -and $reports[0][0] -notmatch 'a start waits' -and [bool](
            $reports[0] | Where-Object { $_ -match '^Cheats are on' }
        )
    }
    $checks += @{
        Name = 'Play brought it up holding the start'
        Ok = $reports[1][0] -match 'a start waits, open$' -and [bool](
            $reports[1] | Where-Object { $_ -match '^Cheats are on' }
        )
    }
    $checks += @{
        Name = 'Play anyway closed it'
        Ok = $reports[2][0] -match ', closed$' -and $reports[2][0] -notmatch 'a start waits'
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
