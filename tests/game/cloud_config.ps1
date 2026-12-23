#!/usr/bin/env pwsh
# cloud config: runs tests/game/cloud_config.cfg through scripts/game_test.ps1
# and checks that the player's own Portal 2 config is untouched: every file in
# the game's Steam Cloud folders (<Steam>/userdata/<account>/620/remote) is the
# same, byte for byte, after the run, so is the install's own portal2/cfg
# folder, and the game's console.log shows the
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

# Steam's folder: the one in the registry on Windows, ~/.local/share/Steam
# (or the ~/.steam/steam link to it) on Linux.
$steam = if ($onWindows) {
    (Get-ItemProperty -LiteralPath 'HKCU:\Software\Valve\Steam' -Name SteamPath -ErrorAction SilentlyContinue).SteamPath
} else {
    @((Join-Path $HOME '.local/share/Steam'), (Join-Path $HOME '.steam/steam')) |
        Where-Object { Test-Path -LiteralPath (Join-Path $_ 'userdata') } |
        Select-Object -First 1
}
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
# the install's own cfg folder, which a run with the install's profile wrote
# into: every file and its SHA-256. read only.
$installCfg = Join-Path $(if ($Game) { $Game } else { Find-GameRoot }) 'portal2/cfg'
function Get-InstallCfgFiles {
    $files = @{}
    foreach ($file in @(Get-ChildItem -LiteralPath $installCfg -Recurse -File -ErrorAction SilentlyContinue)) {
        $files[$file.FullName] = (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash
    }
    return $files
}
$installBefore = Get-InstallCfgFiles
# Windows: Steam's cloud setting for the game, which cl_cloud_settings' change
# callback writes. The Linux engine reads and writes no such setting.
function Get-CloudSetting {
    if ($onWindows) {
        return (
            Get-ItemProperty -LiteralPath 'HKCU:\Software\Valve\Steam\Apps\620' -Name Cloud -ErrorAction SilentlyContinue
        ).Cloud
    }
}
$cloudSetting = Get-CloudSetting

$folder = Join-Path ([IO.Path]::GetTempPath()) ("p2sr-test-cloud-" + [guid]::NewGuid().ToString('N').Substring(0, 8))
$arguments = @{ Script = (Join-Path $PSScriptRoot 'cloud_config.cfg'); DataFolder = $folder }
if ($Build) { $arguments.Build = $Build }
if ($Game) { $arguments.Game = $Game }
& (Join-Path $repo 'scripts/game_test.ps1') @arguments | Out-Null
$passed = $LASTEXITCODE -eq 0

$after = Get-CloudFiles
$otherGame = [bool](Get-RunningGame)
$changed = @(
    $before.Keys | Where-Object { $after[$_] -ne $before[$_] }
) + @(
    $after.Keys | Where-Object { -not $before.ContainsKey($_) }
)
$changed | ForEach-Object { Write-Host "changed in the cloud folder: $(Get-ShownPath $_)" }
$installAfter = Get-InstallCfgFiles
$installChanged = @(
    $installBefore.Keys | Where-Object { $installAfter[$_] -ne $installBefore[$_] }
) + @(
    $installAfter.Keys | Where-Object { -not $installBefore.ContainsKey($_) }
)
$installChanged |
    ForEach-Object { Write-Host "changed in the install's cfg folder: $($_.Substring($installCfg.Length + 1))" }
# only the file this test names is taken away again; anything else that
# changed stays for the maintainer to look at.
foreach ($path in $changed) {
    if (-not $before.ContainsKey($path) -and (Split-Path -Leaf $path) -eq 'p2sr_cloud_check.cfg') {
        Remove-Item -LiteralPath $path -Force
    }
}

$console = Join-Path $folder 'logs/console.log'
$lines = if (Test-Path -LiteralPath $console) { @(Get-Content -LiteralPath $console) } else { @() }
$lines | Where-Object { $_ -match 'Cloud\]|Host_WriteConfiguration|read-only' } | ForEach-Object { Write-Host $_ }

$checks = @(
    @{ Name = 'the game test passed'; Ok = $passed },
    @{ Name = 'no other Portal 2 opened meanwhile'; Ok = -not $otherGame },
    @{ Name = 'every cloud file the same, none added'; Ok = $changed.Count -eq 0 },
    @{ Name = "every file in the install's portal2/cfg the same, none added"; Ok = $installChanged.Count -eq 0 },
    @{ Name = "Steam's cloud setting for Portal 2 the same"; Ok = (Get-CloudSetting) -eq $cloudSetting },
    @{
        Name = 'config.cfg refused as read-only'
        Ok = [bool]($lines | Where-Object { $_ -match 'Config file cfg/config\.cfg is read-only' })
    },
    @{
        Name = 'p2sr_cloud_check.cfg written to the test profile'
        Ok = [bool]($lines | Where-Object { $_ -match 'Host_WriteConfiguration: Wrote cfg/p2sr_cloud_check\.cfg' })
    },
    @{
        Name = 'nothing saved in remote storage'
        Ok = -not ($lines | Where-Object { $_ -match '\[Cloud\]: \w+ saving' })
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
