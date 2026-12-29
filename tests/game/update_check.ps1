#!/usr/bin/env pwsh
# update_check: runs tests/game/update_check.cfg through scripts/game_test.ps1 with
# the releases address pointed at a stub on 127.0.0.1 that this script serves. The stub
# announces v9.9.9, so the client must show the toast and log its line; the stub must get
# exactly one request with only the generic User-Agent. Needs a release build of the
# client (a dev build never asks): build with P2SR_VERSION set, e.g. 0.1.0.
# Exit code 0 when every check holds.
#
#   $env:P2SR_VERSION = '0.1.0'; pwsh scripts/build.ps1 -SkipTests
#   pwsh tests/game/update_check.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/test_settings.ps1')

. (Join-Path $repo 'scripts/lib/test_update_server.ps1')

$folder = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-update-' + [guid]::NewGuid().ToString('N').Substring(0, 8))
New-Item -ItemType Directory -Force -Path $folder | Out-Null
$requests = Join-Path $folder 'requests.txt'
$server = Start-TestReleaseServer $folder '9.9.9'

$failures = 0
try {
    $data = Join-Path $folder 'data'
    New-Item -ItemType Directory -Force -Path $data | Out-Null
    Write-TestSettings $data "console_details = 1`nupdate_check.test_url = `"$($server.Url)`"`n"

    $arguments = @{ Script = (Join-Path $PSScriptRoot 'update_check.cfg'); DataFolder = $data }
    if ($Build) { $arguments.Build = $Build }
    if ($Game) { $arguments.Game = $Game }
    & (Join-Path $repo 'scripts/game_test.ps1') @arguments | Out-Null
    $passed = $LASTEXITCODE -eq 0

    $console = Join-Path $data 'logs/console.log'
    $lines = if (Test-Path -LiteralPath $console) {
        @(Get-Content -LiteralPath $console | Where-Object { $_ -match '^\[p2sr\]\s+update check' })
    } else {
        @('no console.log')
    }
    $heads = if (Test-Path -LiteralPath $requests) { Get-Content -LiteralPath $requests -Raw } else { '' }
    $count = ([regex]::Matches($heads, '(?m)^GET ')).Count
    $agent = [regex]::Match($heads, '(?mi)^User-Agent: (.*)$').Groups[1].Value
    $cache = Join-Path $data 'cache/update_check.json'
    Write-Host "update_check: game test $(if ($passed) { 'passed' } else { 'failed' }); $count request(s), User-Agent '$agent'"
    $lines | ForEach-Object { Write-Host "  $_" }
    if (Test-Path -LiteralPath $cache) {
        Write-Host "  cache: $((Get-Content -LiteralPath $cache -Raw) -replace '\s+', ' ')"
    }

    if (-not $passed) { $failures++ }
    if ($count -ne 1) { Write-Host 'FAIL: expected exactly one request to the stub'; $failures++ }
    if ($agent.Trim() -notmatch '^P2SR-Client/[0-9]+[.][0-9]+[.][0-9]+(-[a-z0-9.]+)?$') {
        Write-Host 'FAIL: the User-Agent should be P2SR-Client/<version> only'; $failures++
    }
    if (-not ($lines -match 'toast: Version 9\.9\.9 is out\.')) { Write-Host 'FAIL: no toast line'; $failures++ }
} finally {
    Remove-Job -Job $server.Job -Force -ErrorAction SilentlyContinue
    Remove-Item -LiteralPath $folder -Recurse -Force -ErrorAction Continue
}

if ($failures) { exit 1 }
Write-Host 'PASS'
exit 0
