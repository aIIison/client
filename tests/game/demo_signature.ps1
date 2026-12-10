#!/usr/bin/env pwsh
# A recorded demo's seal is signed, and one changed byte breaks it (#980).
# Runs tests/game/demo_signature.cfg through scripts/game_test.ps1 with a
# throwaway user data folder of its own. While the game waits, it copies the
# attempt's demo to demos/patched.dem with one byte changed; then it checks
# the run's console.log. Exit code 0 when every check passed.
#
#   powershell -NoProfile -File tests/game/demo_signature.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)

# the run's own user data, never the player's.
$data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-data-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Force -Path $data | Out-Null
$data = (Resolve-Path -LiteralPath $data).Path
$leaf = Split-Path -Leaf $data

$arguments = @{ Script = (Join-Path $PSScriptRoot 'demo_signature.cfg'); DataFolder = $data; TimeoutSeconds = 420 }
if ($Build) { $arguments.Build = $Build }
if ($Game) { $arguments.Game = $Game }
$run = Start-Job -ScriptBlock {
    param($gameTest, $arguments)
    & $gameTest @arguments 6>&1 | ForEach-Object { "$_" }
    "game test exit $LASTEXITCODE"
} -ArgumentList (Join-Path $repo 'scripts/game_test.ps1'), $arguments

# the game's console log is in its test profile while it runs: the one that
# names this run's data folder. when it has verified the attempt's demo,
# copy that demo with one byte changed.
$patched = Join-Path $data 'demos/patched.dem'
$deadline = (Get-Date).AddSeconds(400)
$profiles = Join-Path ([IO.Path]::GetTempPath()) 'p2sr-test'
while ((Get-Date) -lt $deadline -and $run.State -eq 'Running' -and -not (Test-Path -LiteralPath $patched)) {
    Start-Sleep -Seconds 1
    if (-not (Test-Path -LiteralPath $profiles)) { continue }
    foreach ($console in Get-ChildItem -LiteralPath $profiles -Directory | ForEach-Object { Join-Path $_.FullName 'portal2/console.log' }) {
        if (-not (Test-Path -LiteralPath $console)) { continue }
        $verified = Select-String -LiteralPath $console -Pattern ('^\[p2sr\] demo verify: (.*' + [regex]::Escape($leaf) + '.*\.dem)$') | Select-Object -First 1
        if (-not $verified) { continue }
        $demo = $verified.Matches[0].Groups[1].Value
        $bytes = [IO.File]::ReadAllBytes($demo)
        $bytes[[int]($bytes.Length / 2)] = $bytes[[int]($bytes.Length / 2)] -bxor 1
        [IO.File]::WriteAllBytes($patched, $bytes)
        Write-Host "patched one byte of $(Split-Path -Leaf $demo) into demos/patched.dem"
        break
    }
}

$output = Receive-Job -Job $run -Wait
Remove-Job -Job $run
$output | ForEach-Object { Write-Host $_ }
if (($output | Select-Object -Last 1) -ne 'game test exit 0') {
    Write-Host 'FAIL: the game test itself failed'
    exit 1
}
$console = Join-Path $data 'logs/console.log'
if (-not (Test-Path -LiteralPath $console)) {
    Write-Host "FAIL: no console.log at $console"
    exit 1
}
$lines = @(Get-Content -LiteralPath $console -Encoding UTF8)

$failed = $false
function Test-Check([string]$name, [bool]$ok, [string]$detail) {
    if ($ok) { Write-Host "ok: $name" } else { Write-Host "FAIL: $name ($detail)"; $script:failed = $true }
}
# the lines one p2sr_demo_verify printed, from its "demo verify:" line on.
function Get-Report([string]$file) {
    $start = -1
    for ($index = 0; $index -lt $lines.Count; ++$index) {
        if ($lines[$index] -match '^\[p2sr\] demo verify: ' -and $lines[$index] -match $file) { $start = $index; break }
    }
    if ($start -lt 0) { return @() }
    $report = @($lines[$start])
    for ($index = $start + 1; $index -lt $lines.Count -and $lines[$index] -match '^\[p2sr\]   '; ++$index) { $report += $lines[$index] }
    return $report
}

# the first verify is the attempt's demo, the newest one.
$attempt = @(Get-Report '\.dem$')
$copy = @(Get-Report 'patched\.dem$')
$attemptText = ($attempt | Select-Object -First 10) -join ' | '
$copyText = ($copy | Select-Object -First 4) -join ' | '
Test-Check 'the verify command read the attempt''s demo' ($attempt.Count -gt 1) $attemptText
Test-Check 'the attempt''s checksum matches' (@($attempt -match '^\[p2sr\]   checksum: matches').Count -eq 1) $attemptText
Test-Check 'the attempt is signed by a development build' (@($attempt -match '^\[p2sr\]   signature: development build$').Count -eq 1) $attemptText
Test-Check 'the signed fields are there' (@($attempt -match '^\[p2sr\]   signed: p2sr_build = development$').Count -eq 1 -and @($attempt -match '^\[p2sr\]   signed: p2sr_badge = ').Count -eq 1) $attemptText
Test-Check 'the patched copy was made' (Test-Path -LiteralPath $patched) $patched
Test-Check 'the patched copy is invalid' (@($copy -match '^\[p2sr\]   signature: invalid \(edited after sealing\)$').Count -eq 1) $copyText

if ($failed) {
    Write-Host "user data kept in $data"
    exit 1
}
Remove-Item -LiteralPath $data -Recurse -Force -ErrorAction SilentlyContinue
Write-Host 'PASS'
exit 0
