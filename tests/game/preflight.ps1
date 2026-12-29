#!/usr/bin/env pwsh
# preflight: runs tests/game/preflight.cfg through scripts/game_test.ps1
# and checks its console.log: the main menu's badge opened the pre-run check,
# which listed Practice mode first, and a click on its Switch to Run button put
# the client in Run mode and took the line away. Exit code 0 when every check
# holds.
#
#   pwsh tests/game/preflight.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$folder = Join-Path (
    [IO.Path]::GetTempPath()
) (
    "p2sr-test-preflight-" + [guid]::NewGuid().ToString('N').Substring(0, 8)
)
$arguments = @{ Script = (Join-Path $PSScriptRoot 'preflight.cfg'); DataFolder = $folder }
if ($Build) { $arguments.Build = $Build }
if ($Game) { $arguments.Game = $Game }
& (Join-Path $repo 'scripts/game_test.ps1') @arguments | Out-Null
$passed = $LASTEXITCODE -eq 0

$console = Join-Path $folder 'logs/console.log'
$lines = if (Test-Path -LiteralPath $console) { @(Get-Content -LiteralPath $console -Encoding UTF8) } else { @() }
$lines |
    Where-Object {
        $_ -match 'pre-run check|^\[p2sr\]   |ui probe   (clicked|documents)|^\[p2sr\] (run|practice) mode'
    } |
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
    @{ Name = 'four reports'; Ok = $reports.Count -eq 4 }
)
if ($reports.Count -eq 4) {
    $checks += @{
        Name = 'closed, with Practice mode first'
        Ok = $reports[0][0] -match 'closed$' -and $reports[0][1] -eq "Practice mode (doesn't count): Switch to Run"
    }
    $checks += @{
        Name = 'the badge opened it'; Ok = $reports[1][0] -match 'open$' -and $reports[1][1] -match '^Practice mode'
    }
    $checks += @{
        Name = 'the button fixed the line'
        Ok = $reports[2][0] -match '^Run' -and $reports[2][0] -match 'open$' -and -not (
            $reports[2] | Where-Object { $_ -match '^Practice mode' }
        )
    }
    $checks += @{ Name = 'Back closed it'; Ok = $reports[3][0] -match 'closed$' }
}
$checks += @{ Name = 'Run mode after the fix'; Ok = [bool]($lines | Where-Object { $_ -match '^\[p2sr\] run mode$' }) }

$failures = 0
foreach ($check in $checks) {
    Write-Host "$(if ($check.Ok) { 'ok  ' } else { 'FAIL' }) $($check.Name)"
    if (-not $check.Ok) { $failures++ }
}
Remove-Item -LiteralPath $folder -Recurse -Force -ErrorAction Continue
if ($failures) { exit 1 }
Write-Host 'PASS'
exit 0
