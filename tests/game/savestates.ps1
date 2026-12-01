#!/usr/bin/env pwsh
# Savestates keep their files in the client's user data, never in a game
# folder (#208). Runs tests/game/savestates.cfg through scripts/game_test.ps1
# with its own throwaway user data and checks:
# - the savestate files are in that user data's savestates folder;
# - none appeared in the test profile's SAVE folder (watched while the game
#   runs, since the launcher deletes the profile afterwards), where the level
#   state files of the save do land;
# - the install's SAVE folder is the same before and after (only read);
# - the game saved and loaded the savestate, and the load put the player back.
# Exit code 0 when every check passed.
#
#   pwsh tests/game/savestates.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/game_process.ps1')
if (-not $Game) { $Game = Find-GameRoot }

# the install's save folder: every file's name, size and time, only read.
$installSaves = Join-Path $Game 'portal2/SAVE'
function Get-SaveListing {
    if (-not (Test-Path -LiteralPath $installSaves)) { return '' }
    (Get-ChildItem -LiteralPath $installSaves -Recurse -File | Sort-Object FullName |
        ForEach-Object { $_.FullName + ':' + $_.Length + ':' + $_.LastWriteTimeUtc.Ticks }) -join ';'
}
$installBefore = Get-SaveListing

# the test profile's save folder exists only while the game runs: a watcher
# lists the files that appear in the SAVE folder of every profile made after
# now.
$started = Get-Date
$profiles = Join-Path ([IO.Path]::GetTempPath()) 'p2sr-test'
$seenFile = Join-Path ([IO.Path]::GetTempPath()) ("p2sr-savestates-seen-" + [guid]::NewGuid().ToString('N') + '.txt')
$watcher = Start-Job -ArgumentList $profiles, $started, $seenFile -ScriptBlock {
    param($profiles, $started, $seenFile)
    $seen = @{}
    while ($true) {
        if (Test-Path -LiteralPath $profiles) {
            Get-ChildItem -LiteralPath $profiles -Directory -Filter 'game-test-*' -ErrorAction SilentlyContinue |
                Where-Object { $_.CreationTime -ge $started } | ForEach-Object {
                    $save = Join-Path $_.FullName 'portal2/SAVE'
                    if (Test-Path -LiteralPath $save) {
                        Get-ChildItem -LiteralPath $save -Recurse -File -ErrorAction SilentlyContinue | ForEach-Object {
                            if (-not $seen.ContainsKey($_.Name)) { $seen[$_.Name] = $true; Add-Content -LiteralPath $seenFile -Value $_.Name }
                        }
                    }
                }
        }
        Start-Sleep -Milliseconds 200
    }
}

try {
    $arguments = @{ Script = (Join-Path $PSScriptRoot 'savestates.cfg'); KeepData = $true; TimeoutSeconds = 420 }
    if ($Build) { $arguments.Build = $Build }
    $arguments.Game = $Game
    $output = & (Join-Path $repo 'scripts/game_test.ps1') @arguments 6>&1 | ForEach-Object { "$_" }
    $testExit = $LASTEXITCODE
} finally {
    Stop-Job $watcher
    Remove-Job $watcher -Force
}
$output | ForEach-Object { Write-Host $_ }
$profileFiles = @()
if (Test-Path -LiteralPath $seenFile) {
    $profileFiles = @(Get-Content -LiteralPath $seenFile)
    Remove-Item -LiteralPath $seenFile -Force
}
Write-Host "files seen in the test profile's SAVE folder: $($profileFiles -join ', ')"
if ($testExit -ne 0) {
    Write-Host 'FAIL: the game test itself failed'
    exit 1
}

$kept = $output | ForEach-Object { [regex]::Match($_, 'user data kept in (.+)$') } | Where-Object Success | Select-Object -Last 1
$data = $kept.Groups[1].Value.Trim()
$console = Join-Path $data 'logs/console.log'
if (-not (Test-Path -LiteralPath $console)) {
    Write-Host "FAIL: no console.log at $console"
    exit 1
}
$lines = Get-Content -LiteralPath $console -Encoding UTF8

$failed = $false
function Test-Check([string]$name, [bool]$ok, [string]$detail) {
    if ($ok) { Write-Host "ok: $name" } else { Write-Host "FAIL: $name ($detail)"; $script:failed = $true }
}

$savestates = Join-Path $data 'savestates'
$stored = @()
if (Test-Path -LiteralPath $savestates) { $stored = @(Get-ChildItem -LiteralPath $savestates -File | ForEach-Object Name) }
Write-Host "files in the user data's savestates folder: $($stored -join ', ')"
Test-Check 'savestate 1 is in the user data' ($stored -contains 'p2sr_savestate_1.sav') ($stored -join ', ')
Test-Check 'savestate 2 (save_async 0) is in the user data' ($stored -contains 'p2sr_savestate_2.sav') ($stored -join ', ')
$leaked = @($profileFiles | Where-Object { $_ -like 'p2sr_savestate_*' })
Test-Check "no savestate file in the test profile's SAVE folder" ($leaked.Count -eq 0) ($leaked -join ', ')
Test-Check "the save's level state files went to the profile's SAVE folder" (@($profileFiles | Where-Object { $_ -match '\.hl[123]$' }).Count -gt 0) 'no .HL? file seen'
Test-Check "the install's SAVE folder is unchanged" ($installBefore -eq (Get-SaveListing)) 'a file in it was added, removed or changed'

Test-Check 'run mode refused the savestate' (@($lines | Where-Object { $_ -match '\[p2sr\].*savestates.*run mode|run mode.*savestates' }).Count -gt 0) 'no refusal line'
Test-Check 'savestates are available' (@($lines | Where-Object { $_ -match 'savestates' -and $_ -match 'unavailable' }).Count -eq 0) (($lines | Where-Object { $_ -match 'savestates' -and $_ -match 'unavailable' }) -join ' | ')
Test-Check 'an unsaved slot is refused' (@($lines | Where-Object { $_ -match "savestate 9 isn't saved" }).Count -gt 0) 'no refusal line'
# the game prints "Saving game to" only in developer mode; every save logs
# the size of each level it packs ("SAVEGAME: ...") right after our line.
$saveLine = [array]::FindIndex([string[]]$lines, [Predicate[string]] { param($line) $line -match '\[p2sr\] saving savestate 1' })
Test-Check 'the game saved savestate 1' ($saveLine -ge 0 -and $saveLine + 1 -lt $lines.Count -and $lines[$saveLine + 1] -match '^SAVEGAME:') 'no SAVEGAME line after "saving savestate 1"'
Test-Check 'the game loaded savestate 1' (@($lines | Where-Object { $_ -match 'Loading game from .*p2sr_savestate_1\.sav' }).Count -gt 0) 'no "Loading game from" line'
# the game removes files of its own that may not exist (textwindow_temp.html):
# only errors about a save count.
$failures = @($lines | Where-Object { $_ -match 'Save failed|invalid file name|Error loading|(Unable to|Couldn''t) .*(p2sr_savestate|\.sav|\.hl\d)' })
Test-Check 'no save or load errors' ($failures.Count -eq 0) ($failures -join ' | ')

# getpos prints "setpos x y z;setang ...": the first and the last match.
$positions = @($lines | Where-Object { $_ -match '^setpos -?\d' } | ForEach-Object { ($_ -split ';')[0] })
Write-Host "positions: $($positions -join ' | ')"
Test-Check 'the load put the player back' ($positions.Count -ge 3 -and $positions[0] -eq $positions[-1] -and $positions[1] -ne $positions[0]) ($positions -join ' | ')

if ($failed) { exit 1 }
Write-Host 'PASS'
exit 0
