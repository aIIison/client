#!/usr/bin/env pwsh
# the Position HUD element's eye: runs tests/game/position_eye.cfg
# through scripts/game_test.ps1 with the element shown in every layout and
# pointed at the eye, then prints the HUD's position next to the player's
# origin from the same moments.
#
#   pwsh tests/game/position_eye.ps1
param(
    [string]$Build = '',
    [string]$Game = '',
    # keep the run's user data folder (logs, captures) after a pass
    [switch]$KeepData
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$folder = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-eye-' + [guid]::NewGuid().ToString('N').Substring(0, 8))
New-Item -ItemType Directory -Force -Path $folder | Out-Null
$element = '{ "shown": true, "options": { "point": "eye" } }'
$layouts = (
    'cm', 'fullgame', 'practice' | ForEach-Object { "`"$_`": { `"elements`": { `"position`": $element } }" }
) -join ', '
[IO.File]::WriteAllText((Join-Path $folder 'hud_layouts.json'), "{ `"version`": 1, `"layouts`": { $layouts } }")

$arguments = @{ Script = (Join-Path $PSScriptRoot 'position_eye.cfg'); DataFolder = $folder }
if ($Build) { $arguments.Build = $Build }
if ($Game) { $arguments.Game = $Game }
& (Join-Path $repo 'scripts/game_test.ps1') @arguments | Out-Null
$passed = $LASTEXITCODE -eq 0
Get-Content -LiteralPath (Join-Path $folder 'logs/console.log') |
    Where-Object { $_ -match 'position_eye|hud values|client player|server player|hud layout|view offset' } |
    ForEach-Object { Write-Host $_ }
if ($passed -and -not $KeepData) {
    Remove-Item -LiteralPath $folder -Recurse -Force -ErrorAction Continue
} else {
    Write-Host "user data kept in $folder"
}
exit $(if ($passed) { 0 } else { 1 })
