#!/usr/bin/env pwsh
# cloud config (#866): runs tests/game/cloud_config.cfg through scripts/game_test.ps1
# and checks that the player's own Portal 2 config is untouched: every file in
# the game's Steam Cloud folders (<Steam>/userdata/<account>/620/remote) is the
# same, byte for byte, after the run, and the game's console.log shows the
# config writer refusing the test profile's config.cfg and copying nothing into
# the cloud. Exit code 0 when every check holds, 2 when it can't run.
#
#   pwsh tests/game/cloud_config.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/game_process.ps1')

# a Linux run uses the install's own profile, where host_writeconfig would
# write into the game folder; it gets a test profile first.
if (-not $onWindows) { Write-Host 'skipped: Linux test runs have no profile of their own yet (#868)'; exit 2 }

$steam = (Get-ItemProperty -LiteralPath 'HKCU:\Software\Valve\Steam' -Name SteamPath -ErrorAction SilentlyContinue).SteamPath
$remotes = @(if ($steam -and (Test-Path -LiteralPath (Join-Path $steam 'userdata'))) {
        Get-ChildItem -LiteralPath (Join-Path $steam 'userdata') -Directory |
            ForEach-Object { Join-Path $_.FullName '620/remote' } |
            Where-Object { Test-Path -LiteralPath $_ -PathType Container } |
            ForEach-Object { Get-Item -LiteralPath $_ }
    })
if (-not $remotes) { Write-Host "skipped: no Portal 2 Steam Cloud folder under Steam's userdata"; exit 2 }

# every file in the cloud folders: its path (never printed with the account
# folder) and SHA-256. read only.
function Get-CloudFiles {
    $files = @{}
    foreach ($remote in $remotes) {
        foreach ($file in Get-ChildItem -LiteralPath $remote.FullName -Recurse -File) {
            $files[$file.FullName] = (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash
        }
    }
    return $files
}

function Get-ShownPath([string]$Path) {
    foreach ($remote in $remotes) {
        if ($Path.StartsWith($remote.FullName)) { return $Path.Substring($remote.FullName.Length + 1) }
    }
    return $Path
}

# the player's game writes its own config when it quits; the comparison is
# only fair with no other Portal 2 open before and after the run.
Wait-NoOtherGame
$before = Get-CloudFiles
$cloudSetting = (Get-ItemProperty -LiteralPath 'HKCU:\Software\Valve\Steam\Apps\620' -Name Cloud -ErrorAction SilentlyContinue).Cloud

$folder = Join-Path ([IO.Path]::GetTempPath()) ("p2sr-test-cloud-" + [guid]::NewGuid().ToString('N').Substring(0, 8))
$arguments = @{ Script = (Join-Path $PSScriptRoot 'cloud_config.cfg'); DataFolder = $folder }
if ($Build) { $arguments.Build = $Build }
if ($Game) { $arguments.Game = $Game }
& (Join-Path $repo 'scripts/game_test.ps1') @arguments | Out-Null
$passed = $LASTEXITCODE -eq 0

$after = Get-CloudFiles
$otherGame = [bool](Get-RunningGame)
$changed = @($before.Keys | Where-Object { $after[$_] -ne $before[$_] }) + @($after.Keys | Where-Object { -not $before.ContainsKey($_) })
$changed | ForEach-Object { Write-Host "changed in the cloud folder: $(Get-ShownPath $_)" }
# only the file this test names is taken away again; anything else that
# changed stays for the maintainer to look at.
foreach ($path in $changed) {
    if (-not $before.ContainsKey($path) -and (Split-Path -Leaf $path) -eq 'p2sr_cloud_check.cfg') { Remove-Item -LiteralPath $path -Force }
}

$console = Join-Path $folder 'logs/console.log'
$lines = if (Test-Path -LiteralPath $console) { @(Get-Content -LiteralPath $console) } else { @() }
$lines | Where-Object { $_ -match 'Cloud\]|Host_WriteConfiguration|read-only' } | ForEach-Object { Write-Host $_ }

$checks = @(
    @{ Name = 'the game test passed'; Ok = $passed },
    @{ Name = 'no other Portal 2 opened meanwhile'; Ok = -not $otherGame },
    @{ Name = 'every cloud file the same, none added'; Ok = $changed.Count -eq 0 },
    @{ Name = "Steam's cloud setting for Portal 2 the same"; Ok = (Get-ItemProperty -LiteralPath 'HKCU:\Software\Valve\Steam\Apps\620' -Name Cloud -ErrorAction SilentlyContinue).Cloud -eq $cloudSetting },
    @{ Name = 'config.cfg refused as read-only'; Ok = [bool]($lines | Where-Object { $_ -match 'Config file cfg/config\.cfg is read-only' }) },
    @{ Name = 'p2sr_cloud_check.cfg written to the test profile'; Ok = [bool]($lines | Where-Object { $_ -match 'Host_WriteConfiguration: Wrote cfg/p2sr_cloud_check\.cfg' }) },
    @{ Name = 'nothing saved in remote storage'; Ok = -not ($lines | Where-Object { $_ -match '\[Cloud\]: \w+ saving' }) }
)

$failures = 0
foreach ($check in $checks) {
    Write-Host "$(if ($check.Ok) { 'ok  ' } else { 'FAIL' }) $($check.Name)"
    if (-not $check.Ok) { $failures++ }
}
Remove-Item -LiteralPath $folder -Recurse -Force -ErrorAction SilentlyContinue
if ($failures) { exit 1 }
Write-Host 'PASS'
exit 0
