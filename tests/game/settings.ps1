#!/usr/bin/env pwsh
# Check the pages and number edits reported by settings.cfg. A missed click
# or a closed page still lets the script reach p2sr_pass.
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/test_checks.ps1')

$data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-settings-' + [guid]::NewGuid().ToString('N'))
$arguments = @{ Script = (Join-Path $PSScriptRoot 'settings.cfg'); DataFolder = $data }
if ($Build) { $arguments.Build = $Build }
if ($Game) { $arguments.Game = $Game }
& (Join-Path $repo 'scripts/game_test.ps1') @arguments
if ($LASTEXITCODE -ne 0) { exit 1 }

$lines = Get-Content -LiteralPath (Join-Path $data 'logs/console.log') -Encoding UTF8
$failed = $false
$probes = @($lines -match '^\[p2sr\] ui probe ')
$missing = @($probes -match "isn't open|no field")
Test-Check 'every probed page and field was open' ($missing.Count -eq 0) ($missing -join ' | ')

# Each probe lists the open pages from the top down.
$pages = @($probes -match 'shown: (game_options_controls|settings|main_menu|pause)$') -replace '^.*shown: ', ''
$shown = $pages -join ' '
# The main menu stays behind them, the pause menu fades out under them.
Test-Check 'Keys to Video over main_menu' ($shown -match 'game_options_controls main_menu settings main_menu') $shown
Test-Check 'Keys to Video over pause' ($shown -match ' pause game_options_controls settings$') $shown

# The next probe after each edit reports the text the field kept.
$values = @()
$edited = $false
foreach ($line in $probes) {
    if ($line -match 'typing into field 3:') {
        $edited = $true
    } elseif ($edited -and $line -match 'field 3: "([^"]*)"') {
        $values += $Matches[1]
        $edited = $false
    }
}
$expected = '-', '0.', '', '1.0', '0.2', '1.5', '2.0', '1.0'
Test-Check 'Intensity keeps partial text, rejects invalid input, accepts a comma and clamps on commit' (
    ($values -join '|') -ceq ($expected -join '|')
) ($values -join ' | ')

if ($failed) {
    Write-Host "user data kept in $data"
    exit 1
}
Remove-Item -LiteralPath $data -Recurse -Force
Write-Host 'PASS'
exit 0
