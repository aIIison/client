#!/usr/bin/env pwsh
# The run history in real use. Runs the client the way a player does:
# installed into a folder of its own and started without -p2sr_data, so it
# uses its default user data folder, which scripts/game_test.ps1 -Installed
# points at a throwaway folder for the game alone. Two games share that folder:
# tests/game/history_finish.cfg finishes a legal attempt, then
# tests/game/history_next.cfg starts the chamber again after a restart. Checks
# that the first saved a session, the attempt, its splits, the PB, the PB demo
# and the ghost, that the second compares against that PB and races the
# ghost, and that nothing in the player's own user data folder changed, logs
# included. Exit code 0 when every check passed.
#
#   pwsh tests/game/history.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$onWindows = ($PSVersionTable.PSEdition -eq 'Desktop') -or $IsWindows

# the player's own user data folder, which a test never writes: every file in
# it, with its size and time, before and after.
$appData = if ($onWindows) {
    Join-Path $env:APPDATA 'P2SR Client'
} elseif ($env:XDG_DATA_HOME) {
    Join-Path $env:XDG_DATA_HOME 'p2sr-client'
} else {
    Join-Path $HOME '.local/share/p2sr-client'
}

function Get-PlayerFiles {
    if (-not (Test-Path -LiteralPath $appData)) { return @() }
    @(
        Get-ChildItem -LiteralPath $appData -File -Recurse -Force |
            Sort-Object FullName |
            ForEach-Object { "$($_.FullName) $($_.Length) $($_.LastWriteTimeUtc.Ticks)" }
    )
}

$playerBefore = Get-PlayerFiles

$root = Join-Path ([IO.Path]::GetTempPath()) ("p2sr-test-history-" + [guid]::NewGuid().ToString('N'))
$data = Join-Path $root $(if ($onWindows) { 'P2SR Client' } else { 'p2sr-client' })
$failed = $false
function Test-Check([string]$name, [bool]$ok, [string]$detail) {
    if ($ok) { Write-Host "ok: $name" } else { Write-Host "FAIL: $name ($detail)"; $script:failed = $true }
}

# one game; its console.log, or null when the run failed.
function Invoke-Run([string]$script) {
    $arguments = @{
        Script = (Join-Path $PSScriptRoot $script); Installed = $true; DataFolder = $root; TimeoutSeconds = 420
    }
    if ($Build) { $arguments.Build = $Build }
    if ($Game) { $arguments.Game = $Game }
    & (Join-Path $repo 'scripts/game_test.ps1') @arguments 6>&1 | ForEach-Object { Write-Host "$_" }
    if ($LASTEXITCODE -ne 0) { return $null }
    $console = Join-Path $data 'logs/console.log'
    if (-not (Test-Path -LiteralPath $console)) { return @() }
    return @(Get-Content -LiteralPath $console -Encoding UTF8)
}

function Get-Match([string[]]$lines, [string]$pattern) {
    $line = $lines | Where-Object { $_ -match $pattern } | Select-Object -Last 1
    if ($line) { return [regex]::Match($line, $pattern) }
    return $null
}

try {
    $first = Invoke-Run 'history_finish.cfg'
    if ($null -eq $first) {
        Write-Host 'FAIL: the first game test itself failed'
        exit 1
    }

    # the default folder under the run's APPDATA, as a player's would be.
    $boot = Get-Content -LiteralPath (Join-Path $data 'logs/p2sr.log') -ErrorAction SilentlyContinue
    Test-Check 'the installed client used its default user data folder' (
        [bool]($boot | Where-Object { $_ -match 'command line: .*client.p2sr' -and $_ -notmatch '-p2sr_data' })
    ) "no boot log in $data"

    $finished = @($first | Where-Object { $_ -match 'run finished: ' })
    Test-Check 'the finish was saved' (
        $finished.Count -eq 1 -and $finished[0] -match ', Saved;'
    ) (
        $finished -join ' | '
    )
    $uploads = @($first | Where-Object { $_ -match 'PlayerLocal::UpdateLeaderboardData for' })
    Test-Check 'the game never uploaded the finish' ($uploads.Count -eq 0) "$($uploads.Count) upload lines"

    $history = 'run history: this session (\d+) attempts?, 1 PB; sp_a1_intro3: \d+ attempts?, 1 finished, PB (\S+) with 2 splits, PB demo (\S+\.dem)'
    $saved = Get-Match $first $history
    Test-Check 'the session, the attempt, its 2 splits, the PB and its demo are in the store' (
        [bool]$saved
    ) (
        ($first | Where-Object { $_ -match 'run history' }) -join ' | '
    )
    $pb = if ($saved) { $saved.Groups[2].Value } else { '' }
    $demo = if ($saved) { $saved.Groups[3].Value } else { '' }
    Test-Check 'the PB demo is in the demos folder' (
        $demo -and (Test-Path -LiteralPath (Join-Path $data "demos/$demo"))
    ) "demos/$demo"
    Test-Check 'the PB ghost was written' (
        Test-Path -LiteralPath (Join-Path $data 'ghosts/cm/sp_a1_intro3.ghost')
    ) 'no ghosts/cm/sp_a1_intro3.ghost'
    Copy-Item -LiteralPath (
        Join-Path $data 'logs/console.log'
    ) -Destination (
        Join-Path $data 'logs/console_first.log'
    ) -ErrorAction SilentlyContinue

    $next = Invoke-Run 'history_next.cfg'
    if ($null -eq $next) {
        Write-Host 'FAIL: the second game test itself failed'
        exit 1
    }
    Test-Check 'the next attempt compares against the saved PB' (
        [bool](Get-Match $next "compare: pb \(PB\) on sp_a1_intro3, .*; your PB $([regex]::Escape($pb)) from the client with 2 splits")
    ) (
        ($next | Where-Object { $_ -match 'compare: pb' }) -join ' | '
    )
    Test-Check 'its split shows a delta to the PB''s' (
        [bool](Get-Match $next 'compare: Portal Entry \S+ \([+-]?\d+\.\d\d\)')
    ) (
        ($next | Where-Object { $_ -match 'compare: Portal' }) -join ' | '
    )
    Test-Check 'the PB ghost loaded from its file' (
        [bool](Get-Match $next 'ghost: PB ghost for sp_a1_intro3, .*racing it now')
    ) (
        ($next | Where-Object { $_ -match 'ghost:' }) -join ' | '
    )
    $kept = Get-Match $next $history.Replace(
        'this session (\d+) attempts?, 1 PB', 'this session \d+ attempts?, \d+ PBs?'
    )
    Test-Check 'the PB and its demo are still there after a restart' (
        $kept -and $kept.Groups[1].Value -eq $pb -and $kept.Groups[2].Value -eq $demo
    ) (
        ($next | Where-Object { $_ -match 'run history' }) -join ' | '
    )
} finally {
    Remove-Item -LiteralPath $root -Recurse -Force -ErrorAction Continue
}

# a log there may also change while the player plays or another agent's
# older build runs its tests; one that names this run's folder is this run's.
$changed = @(
    Compare-Object -ReferenceObject @($playerBefore) -DifferenceObject @(Get-PlayerFiles) |
        Where-Object SideIndicator -eq '=>' |
        ForEach-Object { $_.InputObject -replace ' \d+ \d+$', '' }
)
$ours = @(
    $changed |
        Where-Object {
            $_ -notmatch '\.log$' -or
                (Select-String -LiteralPath $_ -SimpleMatch $root -Quiet -ErrorAction SilentlyContinue)
        }
)
$others = @($changed | Where-Object { $ours -notcontains $_ })
if ($others.Count -gt 0) {
    Write-Host "note: changed meanwhile without this run's folder in them (the player's game or another build): $($others -join ', ')"
}

Test-Check "nothing of this run reached the player's user data folder" (
    $ours.Count -eq 0
) "changed: $($ours -join ', ')"

if ($failed) { exit 1 }
Write-Host 'PASS'
exit 0
