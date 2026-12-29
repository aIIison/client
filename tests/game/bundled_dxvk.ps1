#!/usr/bin/env pwsh
# the DXVK the game draws through: runs tests/game/bundled_dxvk.cfg through scripts/game_test.ps1 twice. An installed
# client, with an older version's Newer DXVK switch off in its settings, has to draw through the client's own. Without
# that file the game has to start with its own, and p2sr_status has to say why. DXVK's log names the version, and every
# file in the game's bin/ is hashed before and after: nothing in the install may change. Exit code 0 when every check
# holds.
#
#   pwsh tests/game/bundled_dxvk.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/game_process.ps1')
if (-not $Game) { $Game = Find-GameRoot }
$bin = Join-Path $Game 'bin'

# every file under bin/ with its SHA-256, as one text to compare.
function Get-BinHashes {
    $files = Get-ChildItem -LiteralPath $bin -Recurse -File | Sort-Object FullName
    ($files | ForEach-Object { "$((Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash)  $($_.FullName)" }) -join "`n"
}

# one hidden game: whether it passed, DXVK's version line and what p2sr_status said.
function Invoke-Game([string]$Logs, [hashtable]$Arguments) {
    & (Join-Path $repo 'scripts/game_test.ps1') -Script (Join-Path $PSScriptRoot 'bundled_dxvk.cfg') -Game $Game @Arguments | Out-Null
    $passed = $LASTEXITCODE -eq 0

    $dxvkLog = Get-ChildItem -LiteralPath $Logs -Filter '*d3d9*.log' | Select-Object -First 1
    $version = if ($dxvkLog) { Get-Content -LiteralPath $dxvkLog.FullName | Where-Object { $_ -match 'DXVK: v' } | Select-Object -First 1 }
    $status = Get-Content -LiteralPath (Join-Path $Logs 'console.log') -Raw

    return [pscustomobject]@{ Passed = $passed; Version = [string]$version; Status = $status }
}

$failures = 0
function Test-Check([string]$What, [bool]$Holds) {
    Write-Host "$(if ($Holds) { 'ok' } else { 'FAIL' }): $What"
    if (-not $Holds) { $script:failures++ }
}

$before = Get-BinHashes
$folder = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-dxvk-' + [guid]::NewGuid().ToString('N').Substring(0, 8))
$data = Join-Path $folder $(if ($onWindows) { 'P2SR Client' } else { 'p2sr-client' })
New-Item -ItemType Directory -Force -Path $data | Out-Null
Write-TestSettings $data "feature_newer_dxvk = 0`n"

$installed = @{ Installed = $true; DataFolder = $folder }
if ($Build) { $installed.Build = $Build }
$ours = Invoke-Game (Join-Path $data 'logs') $installed
Test-Check "an installed client draws through its own ($($ours.Version))" ($ours.Passed -and $ours.Version -match "v$([regex]::Escape($dxvkVersion))")
Test-Check 'and p2sr_status has nothing on it' ($ours.Status -notmatch 'slower DXVK|newer_dxvk')

# the same client with its DXVK gone.
$client = Join-Path $folder 'client'
$other = Join-Path $folder 'without'
Get-ChildItem -LiteralPath (Join-Path $client 'dxvk') -File | Remove-Item
$theirs = Invoke-Game (Join-Path $other 'logs') @{ Build = $client; DataFolder = $other }
# a game folder that p2boost was used on can have the same version.
Test-Check "without it the game draws through the one it has ($($theirs.Version))" ($theirs.Passed -and $theirs.Version)
Test-Check 'and p2sr_status says why' ($theirs.Status -match 'the game draws through its own, slower DXVK: .* is missing from the client folder')

Remove-Item -LiteralPath $folder -Recurse -Force -ErrorAction Continue
Test-Check "nothing in the game's bin/ changed" ((Get-BinHashes) -eq $before)

if ($failures) { exit 1 }
Write-Host 'PASS'
exit 0
