#!/usr/bin/env pwsh
# first-party mods by hash: runs tests/game/mod_hash.cfg through
# scripts/game_test.ps1 with a copy of the build (its binaries, ui/ and
# triggers/, but no mods/) and a test user data folder whose mods/livesplit is
# the build's LiveSplit bridge with the last byte of its library changed.
# Same id, wrong hash: the mod loads, but as unverified, and the badge says
# so. Nothing is written to the game install or the player's user data. Exit
# code 0 when every check holds, 2 when it can't run.
#
#   pwsh tests/game/mod_hash.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/game_process.ps1')

if (-not $Build) { $Build = Get-BuildFolder }
$mod = Join-Path $Build 'mods/livesplit'
if (-not (Test-Path -LiteralPath $mod)) {
    Write-Host "skipped: no mods/livesplit in $Build; run scripts/build.ps1 first"; exit 2
}
if (-not $Game) {
    try { $Game = Find-GameRoot } catch { Write-Host 'skipped: Portal 2 not found; pass -Game <folder>'; exit 2 }
}

$folder = Join-Path ([IO.Path]::GetTempPath()) ("p2sr-test-mod-hash-" + [guid]::NewGuid().ToString('N').Substring(0, 8))
$client = Join-Path $folder 'client'
$data = Join-Path $folder 'data'
New-Item -ItemType Directory -Force -Path $client, (Join-Path $data 'mods') | Out-Null
$binaries = if ($onWindows) { 'p2sr.exe', 'p2sr_core.dll' } else { 'p2sr', 'p2sr_core.so' }
foreach ($name in @($binaries) + 'ui', 'triggers', 'version.txt') {
    $from = Join-Path $Build $name
    if (Test-Path -LiteralPath $from) {
        Copy-Item -LiteralPath $from -Destination (Join-Path $client $name) -Recurse -Force
    }
}

# the user's copy, its library's last byte (section padding) flipped.
Copy-Item -LiteralPath $mod -Destination (Join-Path $data 'mods/livesplit') -Recurse -Force
$library = Get-ChildItem -LiteralPath (Join-Path $data 'mods/livesplit/bin') -File | Select-Object -First 1
$bytes = [IO.File]::ReadAllBytes($library.FullName)
$bytes[$bytes.Length - 1] = $bytes[$bytes.Length - 1] -bxor 1
[IO.File]::WriteAllBytes($library.FullName, $bytes)

# test runs switch the bridge off unless the config names it; this one needs it on.
Write-TestSettings $data "mods.livesplit = 1`n"

& (
    Join-Path $repo 'scripts/game_test.ps1'
) -Script (
    Join-Path $PSScriptRoot 'mod_hash.cfg'
) -Build $client -Game $Game -DataFolder $data |
    Out-Null
$passed = $LASTEXITCODE -eq 0

$console = Join-Path $data 'logs/console.log'
$lines = if (Test-Path -LiteralPath $console) { @(Get-Content -LiteralPath $console -Encoding utf8) } else { @() }
$lines | Where-Object { $_ -match 'livesplit|badge:|mods:|- Unverified mods loaded|- Test mode:' } |
    ForEach-Object { Write-Host $_ }

$checks = @(
    @{ Name = 'the game test passed'; Ok = $passed },
    @{
        Name = 'p2sr_status lists livesplit as loaded and unverified'
        Ok = [bool]($lines | Where-Object { $_ -match 'livesplit\s+\S+\s+native\s+loaded \(unverified\)' })
    },
    @{
        Name = 'p2sr_status says unverified mods are loaded'
        Ok = [bool]($lines | Where-Object { $_ -match 'mods: .*unverified mods loaded' })
    },
    @{
        Name = 'the badge rules out a test launch'
        Ok = ($lines -match 'badge: Run .* not legal') -and ($lines -match ' - Test mode: started with -p2sr_test')
    },
    @{
        Name = 'the badge also lists the unverified mods'
        Ok = [bool]($lines -match '^\[p2sr\]\s+- Unverified mods loaded$')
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
