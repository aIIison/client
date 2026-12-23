#!/usr/bin/env pwsh
# newer_dxvk: runs tests/game/newer_dxvk.cfg through scripts/game_test.ps1
# twice, the way a player runs the client (-Installed, so the client folder has
# dxvk/), once with Newer DXVK on and once off. With it on, the boot log must
# show the client folder's dxvk_d3d9.dll loading and never the game's; off,
# the game's own. Every file in the game's bin/ is hashed before and after:
# nothing in the install may change. Exit code 0 when every check holds.
#
#   pwsh tests/game/newer_dxvk.ps1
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
    (
        $files |
            ForEach-Object {
                "$((Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash)  $($_.FullName.Substring($bin.Length + 1))"
            }
    ) -join "`n"
}

$before = Get-BinHashes
$failures = 0
foreach ($case in @(@{ Name = 'on'; Value = 1 }, @{ Name = 'off'; Value = 0 })) {
    $folder = Join-Path (
        [IO.Path]::GetTempPath()
    ) (
        "p2sr-test-dxvk-$($case.Name)-" + [guid]::NewGuid().ToString('N').Substring(0, 8)
    )
    $data = Join-Path $folder 'P2SR Client'
    New-Item -ItemType Directory -Force -Path $data | Out-Null
    Write-TestSettings $data "feature_newer_dxvk = $($case.Value)`n"

    $arguments = @{ Script = (Join-Path $PSScriptRoot 'newer_dxvk.cfg'); Installed = $true; DataFolder = $folder }
    if ($Build) { $arguments.Build = $Build }
    if ($Game) { $arguments.Game = $Game }
    & (Join-Path $repo 'scripts/game_test.ps1') @arguments | Out-Null
    $passed = $LASTEXITCODE -eq 0

    # the modules the boot log saw loading, and DXVK's own version line.
    $loaded = @(
        Get-Content -LiteralPath (Join-Path $data 'logs/p2sr.log') |
            Where-Object { $_ -match 'module loaded: (.*\\dxvk_d3d9\.dll)$' } |
            ForEach-Object { $Matches[1] }
    )
    $versionLog = Join-Path $data 'logs/portal2_d3d9.log'
    $version = if (Test-Path -LiteralPath $versionLog) {
        (Get-Content -LiteralPath $versionLog | Where-Object { $_ -match 'DXVK: v' } | Select-Object -First 1)
    } else {
        'no DXVK log'
    }
    $status = Join-Path $data 'logs/console.log'
    $row = if (Test-Path -LiteralPath $status) {
        (
            Get-Content -LiteralPath $status |
                Where-Object { $_ -match '^\[p2sr\]\s+newer_dxvk ' } |
                Select-Object -First 1
        )
    } else {
        'no console.log'
    }

    $expected = if ($case.Value) {
        Join-Path $folder 'client\dxvk\dxvk_d3d9.dll'
    } else {
        Join-Path $bin 'dxvk_d3d9.dll'
    }
    $ok = $passed -and $loaded.Count -eq 1 -and $loaded[0] -ieq $expected
    Write-Host "newer_dxvk $($case.Name): game test $(if ($passed) { 'passed' } else { 'failed' }); dxvk_d3d9.dll loaded from $($loaded -join ', '); $version; status: $row"
    if (-not $ok) {
        Write-Host "FAIL: expected exactly $expected"
        $failures++
    }
    Remove-Item -LiteralPath $folder -Recurse -Force -ErrorAction Continue
}

$after = Get-BinHashes
if ($after -ne $before) {
    Write-Host "FAIL: the game's bin/ changed"
    $failures++
} else {
    $count = ($before -split "`n").Count
    $digest = [BitConverter]::ToString(
        [Security.Cryptography.SHA256]::Create().ComputeHash([Text.Encoding]::UTF8.GetBytes($before))
    ).Replace(
        '-', ''
    )
    Write-Host "bin/ unchanged: $count files hash the same before and after (SHA-256 of the list $digest)"
}

if ($failures) { exit 1 }
Write-Host 'PASS'
exit 0
