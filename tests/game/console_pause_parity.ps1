#!/usr/bin/env pwsh
# The console pause, stock against the client's: runs
# tests/game/console_pause_parity.cfg once through scripts/game_test.ps1 and
# compares the two halves of its console.log. After each marker ([parity]
# open, close, quick) it takes the pause trace's frames and reduces each to
# what the pause decides: paused or not, and how far the server's tick, the
# client's tick and the client's time moved since the marker. Both consoles
# must give the same rows. -Table prints them as a markdown table (the PR's
# per-tick table). Exit code 0 when they match.
#
#   pwsh tests/game/console_pause_parity.ps1 [-Table] [-Log <console.log>]
param(
    [string]$Build = '',
    [string]$Game = '',
    # keep the run's user data folder (logs, captures) after a pass
    [switch]$KeepData,
    # the script to run: tests/game/console_pause_wakeup.cfg runs Betsrighter's landing
    [string]$Script = '',
    # compare an existing run's console.log instead of starting the game
    [string]$Log = '',
    [switch]$Table,
    [int]$Frames = 12
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)

$passed = $true
if (-not $Log) {
    $data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-data-parity-' + [guid]::NewGuid().ToString('N'))
    if (-not $Script) { $Script = Join-Path $PSScriptRoot 'console_pause_parity.cfg' }
    $arguments = @{ Script = $Script; DataFolder = $data; TimeoutSeconds = 420 }
    if ($Build) { $arguments.Build = $Build }
    if ($Game) { $arguments.Game = $Game }
    $output = & (Join-Path $repo 'scripts/game_test.ps1') @arguments 6>&1 | ForEach-Object { "$_" }
    $output | ForEach-Object { Write-Host $_ }
    $passed = ($output | Select-Object -Last 1) -eq 'PASS'
    $Log = Join-Path $data 'logs/console.log'
}
$lines = @(Get-Content -LiteralPath $Log -Encoding UTF8 | ForEach-Object { $_.Trim() })

# one side's trials: "<kind>, <phase>" -> the trace rows after the marker,
# relative to the first. the phase is whether the frame the command runs in
# runs ticks: Portal 2 runs two ticks every other frame, and a pause that
# lands in a frame with ticks stops them, so trials compare phase by phase.
function Get-Side([string]$Side) {
    $begin = [array]::IndexOf($lines, "[parity] $Side begin")
    $end = [array]::IndexOf($lines, "[parity] $Side end")
    $trials = [ordered]@{}
    if ($begin -lt 0 -or $end -le $begin) { return $trials }
    $kind = $null; $rows = $null; $previous = $null
    $finish = {
        if ($kind -and $rows.Count -gt 1 -and $previous) {
            # the command runs in the frame after the marker's row 0: it runs
            # ticks when row 0's frame didn't (they alternate).
            $phase = if ($rows[0].Client -eq $previous.Client) { 'ticks' } else { 'no ticks' }
            $key = "$kind, command in a frame with $phase"
            $all = @($rows)
            if ($kind -eq 'close' -or $kind -eq 'esc') {
                # paused, the ticks show no phase. the unpause the engine
                # queues (HideGameUI) runs one or two frames after the
                # command, varying between game sessions with either console
                # (docs/re/console.md), so these compare from the last
                # paused frame and the wait is printed on its own.
                $waited = 0
                while ($waited + 1 -lt $all.Count -and $all[$waited + 1].Paused -eq 1) { ++$waited }
                $key = "$kind (from the last paused frame)"
                $script:waits += ,('{0} {1}: unpaused {2} frame(s) after the command' -f $Side, $kind, ($waited + 1))
                $all = @($all[$waited..($all.Count - 1)])
            }
            if (-not $trials.Contains($key)) {
                $first = $all[0]
                $trials[$key] = @(
                    $all |
                        ForEach-Object {
                            '{0} {1} {2} {3:0.000}' -f $_.Paused, (
                                $_.Server - $first.Server
                            ), (
                                $_.Client - $first.Client
                            ), (
                                $_.Time - $first.Time
                            )
                        }
                )
            }
        }
    }
    foreach ($line in $lines[$begin..$end]) {
        if ($line -match '^\[parity\] (open|close|quick|esc|land)$') {
            . $finish
            $kind = $Matches[1]; $rows = New-Object System.Collections.ArrayList; $previous = $last
            continue
        }
        if (
            $line -notmatch '^\[p2sr\] pause_trace frame=\d+ paused=(\d) sv_tick=(-?\d+) sv_time=\S+ cl_tick=(-?\d+) cl_time=(\S+)'
        ) {
            continue
        }
        $row = [pscustomobject]@{
            Paused = [int]$Matches[1]; Server = [int]$Matches[2]; Client = [int]$Matches[3]; Time = [double]$Matches[4]
        }
        $last = $row
        if ($kind -and $rows.Count -lt $Frames) { [void]$rows.Add($row) }
    }
    . $finish
    return $trials
}

$script:waits = @()
$stock = Get-Side 'stock'
$client = Get-Side 'client'
$same = $stock.Count -gt 0 -and $client.Count -gt 0
foreach ($key in $stock.Keys) {
    if (-not $client.Contains($key)) { Write-Host "only the stock console has: $key"; continue }
    $stockLines = @($stock[$key]); $clientLines = @($client[$key])
    $count = [Math]::Min($stockLines.Count, $clientLines.Count)
    if ($Table) {
        Write-Host "`n**$key** (each frame after the marker: paused, server ticks, client ticks, client time since then)`n"
        Write-Host '| frame | stock | client | |'
        Write-Host '|---|---|---|---|'
    }
    for ($index = 0; $index -lt $count; ++$index) {
        $left = if ($index -lt $stockLines.Count) { $stockLines[$index] } else { '-' }
        $right = if ($index -lt $clientLines.Count) { $clientLines[$index] } else { '-' }
        # the client's time moves by each frame's own length; the pause and
        # the ticks have to match exactly.
        $match = (($left -split ' ')[0..2] -join ' ') -eq (($right -split ' ')[0..2] -join ' ')
        $same = $same -and $match
        if ($Table) {
            Write-Host ('| {0} | {1} | {2} | {3} |' -f $index, $left, $right, $(if ($match) { '' } else { 'differs' }))
        }
    }
}
foreach ($key in $client.Keys) { if (-not $stock.Contains($key)) { Write-Host "only the client's console has: $key" } }
$script:waits | ForEach-Object { Write-Host $_ }

# Betsrighter's check (console_pause_wakeup.cfg): after the landing a hit
# that kills; a death reloads the level. both consoles must give the same.
function Get-Death([string]$Side) {
    $hit = [array]::IndexOf($lines, "[parity] $Side hit")
    $end = [array]::IndexOf($lines, "[parity] $Side end")
    if ($hit -lt 0 -or $end -le $hit) { return $null }
    return [bool](($lines[$hit..$end] -join "`n") -match 'event map_loaded')
}
$stockDeath = Get-Death 'stock'
$clientDeath = Get-Death 'client'
if ($null -ne $stockDeath -or $null -ne $clientDeath) {
    Write-Host (
        'after the landing, the killing hit: stock {0}, client {1}' -f $(
            if ($stockDeath) { 'died' } else { 'lived (betsrighter)' }
        ), $(
            if ($clientDeath) { 'died' } else { 'lived (betsrighter)' }
        )
    )
    $same = $same -and $stockDeath -eq $clientDeath
}

Write-Host ('{0}: the client console pauses as the stock one does' -f $(if ($same) { 'ok' } else { 'FAIL' }))
Write-Host ('{0}: the game test passed' -f $(if ($passed) { 'ok' } else { 'FAIL' }))
if ($same -and $passed) {
    if ($data -and -not $KeepData) { Remove-Item -LiteralPath $data -Recurse -Force -ErrorAction Continue }
    exit 0
}
if ($data) { Write-Host "user data kept in $data" }
exit 1
