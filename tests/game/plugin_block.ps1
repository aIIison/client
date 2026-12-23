#!/usr/bin/env pwsh
# server plugin block: runs tests/game/plugin_block.cfg through
# scripts/game_test.ps1 with an addons/*.vdf that names the game's own sample
# plugin (bin/serverplugin_empty, Valve's, shipped with Portal 2). The vdf is
# copied into the run's test profile, the game's first search path, so the
# engine reads it while it starts as it would one in the game folder; nothing
# is written to the install. Then it reads the game's console.log: the client
# kept the plugin out, p2sr_status lists it as blocked, the plugin's command
# doesn't exist and the run badge has no plugin reason. Exit code 0 when every
# check holds, 2 when it can't run.
#
#   pwsh tests/game/plugin_block.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/game_process.ps1')

# Linux runs have no test profile of their own yet.
if (-not $onWindows) { Write-Host 'skipped: Linux runs have no test profile of their own yet (#868)'; exit 2 }
if (-not $Game) {
    try { $Game = Find-GameRoot } catch { Write-Host 'skipped: Portal 2 not found; pass -Game <folder>'; exit 2 }
}
$plugin = Join-Path $Game 'bin/serverplugin_empty.dll'
if (-not (Test-Path -LiteralPath $plugin)) { Write-Host 'skipped: the game has no bin/serverplugin_empty.dll'; exit 2 }

$folder = Join-Path ([IO.Path]::GetTempPath()) ("p2sr-test-plugins-" + [guid]::NewGuid().ToString('N').Substring(0, 8))
$profileFiles = Join-Path $folder 'profile'
$addons = Join-Path $profileFiles 'addons'
New-Item -ItemType Directory -Force -Path $addons | Out-Null
# the engine loads "file" without its extension, as a plugin's own vdf names it.
$file = (Join-Path $Game 'bin/serverplugin_empty').Replace('\', '/')
Set-Content -LiteralPath (
    Join-Path $addons 'p2sr_test_plugin.vdf'
) -Value "`"Plugin`"`r`n{`r`n`t`"file`" `"$file`"`r`n}`r`n" -Encoding ascii

$arguments = @{
    Script = (Join-Path $PSScriptRoot 'plugin_block.cfg')
    DataFolder = (Join-Path $folder 'data')
    ProfileFiles = $profileFiles
}
if ($Build) { $arguments.Build = $Build }
$arguments.Game = $Game
& (Join-Path $repo 'scripts/game_test.ps1') @arguments | Out-Null
$passed = $LASTEXITCODE -eq 0

$console = Join-Path $folder 'data/logs/console.log'
$lines = if (Test-Path -LiteralPath $console) { @(Get-Content -LiteralPath $console) } else { @() }
$lines |
    Where-Object { $_ -match 'server plugin|empty_version|Emtpy-Plugin|Unverified plugins' } |
    ForEach-Object { Write-Host $_ }

$checks = @(
    @{ Name = 'the game test passed'; Ok = $passed },
    @{
        Name = 'the client said the plugin wasn''t loaded'
        Ok = [bool]($lines | Where-Object { $_ -match '\[p2sr\] server plugin .*serverplugin_empty wasn''t loaded' })
    },
    @{
        Name = 'p2sr_status lists it as blocked'
        Ok = [bool]($lines | Where-Object { $_ -match 'server plugins: blocked 1: serverplugin_empty \(' })
    },
    @{
        Name = 'the plugin''s command doesn''t exist'
        Ok = [bool]($lines | Where-Object { $_ -match 'Unknown command "empty_version"' })
    },
    @{ Name = 'the plugin never ran'; Ok = -not ($lines | Where-Object { $_ -match 'Emtpy-Plugin' }) },
    @{
        Name = 'no plugin reason on the run badge'
        Ok = -not ($lines | Where-Object { $_ -match 'Unverified plugins loaded' })
    }
)

$failures = 0
foreach ($check in $checks) {
    Write-Host "$(if ($check.Ok) { 'ok  ' } else { 'FAIL' }) $($check.Name)"
    if (-not $check.Ok) { $failures++ }
}
Remove-Item -LiteralPath $folder -Recurse -Force -ErrorAction Continue
if ($failures) { exit 1 }
Write-Host 'PASS'
exit 0
