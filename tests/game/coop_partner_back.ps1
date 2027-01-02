#!/usr/bin/env pwsh
# An online full game run whose guest is lost on the way and comes back, between two hidden copies of the game
# (docs/testing-coop.md). The guest leaves, or the line between the two is dead until its game gave up. The host's
# lobby comes back with Go on, the guest joins again, and the run goes on. Exits 1 when the host stays in the level, or
# the two runs aren't the same in the end. The lobby's session and the finished levels are pretended, as in
# coop_run_start.ps1.
#
#   pwsh tests/game/coop_partner_back.ps1                              the guest leaves
#   pwsh tests/game/coop_partner_back.ps1 -InLoad                      it leaves while the next level loads
#   pwsh tests/game/coop_partner_back.ps1 -Cut 40 -Lag 150 -Loss 3
param(
    # how long the line is dead, in seconds. 0: the guest leaves.
    [double]$Cut = 0,
    [switch]$InLoad,
    [int]$Lag = 0,
    [double]$Loss = 0,
    # where the guest joins.
    [int]$Port = 27215,
    [string]$Build = '',
    [string]$Game = '',
    [switch]$KeepData
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/build_folder.ps1')
. (Join-Path $repo 'scripts/lib/test_checks.ps1')

# how long the host may still be in the level, in seconds: what a guest's game waits for a silent server
# (cl_timeout is 30), or the few seconds after which the server lets go of one who left.
$hostLeaves = if ($Cut) { $Cut + 5 } else { 15 }

$limit = 480 + 2 * [int]$Cut
$folder = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-coop-partner-back-' + [guid]::NewGuid().ToString('N'))
$session = Join-Path $folder 'session'
New-Item -ItemType Directory -Force -Path $session | Out-Null

# -- the two scripts --

# a host's own client is in its server's process, as in a real session. only the guest comes through the sockets.
$hosts = @('p2sr_wait_event map_loaded 120', 'net_usesocketsforloopback 1')

# the level the guest is lost in, and the one after it.
$lostIn, $next = if ($InLoad) { 'mp_coop_race_2', 'mp_coop_laser_2' } else { 'mp_coop_doors', 'mp_coop_race_2' }

# both play a level for some seconds and look at the run.
function Get-LevelSteps([string]$Map, [string]$Mark) {
    'p2sr_wait_event coop_level_resume 120'
    'p2sr_wait_seconds 5'
    "p2sr_expect_state map $Map"
    'p2sr_expect_state partner 1'
    "echo [back] $Mark"
    'p2sr_status'
}

function Get-Script([bool]$IsHost) {
    "p2sr_time_limit $limit"
    'p2sr_wait_seconds 3'
    'p2sr_debug_events 1'
    'developer 1'
    'p2sr_expect_state match_session 0'
    'p2sr_expect_state saved_maps 0'
    "p2sr_test_lobby pair `"$($session.Replace('\', '/'))`" $Port"

    if ($IsHost) {
        'sv_allow_lobby_connect_only 0'
        'sv_lan 1'
        'p2sr_fullgame_new'
        'p2sr_wait_seconds 2'
        'echo p2sr_coop_host_ready'
        'p2sr_wait_seconds 45'
        'p2sr_coop_lobby start'
        'p2sr_wait_seconds 1'
        'p2sr_coop_lobby reset'
        $hosts
    } else {
        'net_usesocketsforloopback 1'
        'p2sr_test_lobby join'
    }

    # where the two meet, and again after the reset.
    'p2sr_wait_event coop_level_resume 120'
    Get-LevelSteps 'mp_coop_start' 'start'

    if ($IsHost) { 'p2sr_wait_seconds 1'; 'changelevel mp_coop_doors' }
    Get-LevelSteps 'mp_coop_doors' 'before'

    # the guest is gone: both games go to the menu by themselves.
    if ($Cut) {
        if ($IsHost) { "echo p2sr_coop_cut $Cut" }
    } else {
        if ($InLoad) {
            if ($IsHost) { 'changelevel mp_coop_race_2' }
            'p2sr_wait_event level_end 30'
        }
        if (-not $IsHost) { 'disconnect'; 'p2sr_test_lobby leave' }
        if ($InLoad -and $IsHost) { 'p2sr_wait_event map_loaded 120' }
    }
    "p2sr_wait_seconds $hostLeaves"
    'echo [back] gone'
    'p2sr_status'
    'p2sr_coop_lobby'
    'p2sr_expect_state map'

    # the guest comes back, and the host goes on.
    if ($IsHost) {
        'p2sr_wait_seconds 10'
        'echo [back] goes on'
        'net_usesocketsforloopback 0'
        'p2sr_coop_lobby start'
        $hosts

        # a hidden game without the focus pauses a level it is alone in, and the guest would never get in.
        'p2sr_wait_seconds 8'
        'unpause'
    } else {
        'p2sr_wait_seconds 3'
        'p2sr_test_lobby join'
    }
    Get-LevelSteps $lostIn 'after'

    if ($IsHost) { 'p2sr_wait_seconds 1'; "changelevel $next" }
    Get-LevelSteps $next 'next'
    'p2sr_wait_seconds 2'
    'p2sr_pass'
}

# -- the run --

$hostScript = Join-Path $folder 'host.cfg'
$guestScript = Join-Path $folder 'guest.cfg'
[IO.File]::WriteAllLines($hostScript, [string[]]@(Get-Script $true))
[IO.File]::WriteAllLines($guestScript, [string[]]@(Get-Script $false))

$arguments = @{
    HostScript     = $hostScript
    GuestScript    = $guestScript
    HostSettings   = @('fullgame_category = coop_amc', 'console_hide_known = 0')
    GuestSettings  = @('console_hide_known = 0')
    TimeoutSeconds = $limit
    KeepData       = $true
    Lag            = $Lag
    Loss           = $Loss
    Port           = $Port
}
if ($Build) { $arguments.Build = $Build }
if ($Game) { $arguments.Game = $Game }
$output = @(& (Join-Path $repo 'scripts/coop_test.ps1') @arguments 6>&1 | ForEach-Object { "$_" })
$passed = $LASTEXITCODE -eq 0
$data = @{}
foreach ($line in $output) {
    if ($line -match '^(PASS|FAIL|a game crashed|[\d:.]+ (host|guest): )') { Write-Host $line }
    if ($line -match '^(host|guest) user data kept in (.+)$') { $data[$Matches[1]] = $Matches[2].Trim() }
}

# -- what both saw --

$failed = $false
$ticksASecond = 60
Test-Check 'both scripts ran to their end' $passed 'the line above says where'

# the run as p2sr_status says it behind a mark, and when that was.
function Get-Run([string]$Side, [string]$Mark) {
    $log = [IO.File]::ReadAllText((Join-Path $data[$Side] 'logs/console.log'))
    $run = Get-After $log "`n[back] $Mark" 'fullgame: .* \((\w+)\)(?:, start [\w ]+)?, ([\w ]+), \S+ \((\d+) ticks\), (.+), split per.*'
    if (-not $run) { return $null }

    $line = Get-Content -LiteralPath (Join-Path $data[$Side] 'logs/p2sr.log') -Encoding UTF8 |
        Where-Object { $_ -match "^\S+ \[p2sr\] test: echo \[back\] $Mark" } | Select-Object -First 1
    return @{
        State       = "$($run.Groups[1].Value) $($run.Groups[2].Value), $($run.Groups[4].Value)"
        Ticks       = [int]$run.Groups[3].Value
        Reconnected = $run.Value -match ', reconnected'
        At          = [timespan]($line -split ' ')[0]
    }
}

foreach ($mark in 'start', 'before', 'after', 'next') {
    $ours, $theirs = (Get-Run 'host' $mark), (Get-Run 'guest' $mark)
    if (-not $ours -or -not $theirs) { Test-Check $mark $false 'one of them never came here'; continue }

    $apart = ($ours.Ticks - $theirs.Ticks) / $ticksASecond - ($ours.At - $theirs.At).TotalSeconds
    $same = $ours.State -eq $theirs.State -and $ours.Reconnected -eq $theirs.Reconnected -and [math]::Abs($apart) -le 0.3
    Test-Reading $mark $same "$($ours.State), $($ours.Ticks) ticks, reconnected $($ours.Reconnected); the guest: $($theirs.State), $($theirs.Ticks) ticks, reconnected $($theirs.Reconnected); $([math]::Round($apart, 3)) s apart"
    if ($mark -in 'after', 'next') { Test-Check "$mark`: the run is marked" ($ours.Reconnected) 'not marked' }
}

$validator = Join-Path $(if ($Build) { $Build } else { Get-BuildFolder }) "demo_validator$(if ($env:OS -eq 'Windows_NT') { '.exe' })"
foreach ($side in 'host', 'guest') {
    foreach ($demo in @(Get-ChildItem -Path (Join-Path $data[$side] 'demos') -Recurse -Filter '*.dem' -ErrorAction SilentlyContinue | Sort-Object LastWriteTime)) {
        $ids = (Get-Matches (Get-DemoReport $validator $demo.FullName) ': run id (\w+)') | Select-Object -Unique
        Write-Host "$side demo $($demo.Name), run $($ids -join ', ')"
    }
}

# the run goes on after the lobby, and so do its demos. the one before it was only there to be reset.
foreach ($side in 'host', 'guest') {
    $folders = @(Get-ChildItem -Path (Join-Path $data[$side] 'demos/fullgame/coop_amc') -Directory -ErrorAction SilentlyContinue)
    Test-Check "the $side has the run's demos in one folder" ($folders.Count -eq 2) "$($folders.Count - 1) folders"
}

if ($KeepData) { foreach ($side in $data.Keys) { Write-Host "$side data: $($data[$side])" } }
else { foreach ($side in $data.Keys) { Remove-Item -LiteralPath $data[$side] -Recurse -Force } }
Remove-Item -LiteralPath $folder -Recurse -Force
exit [int]$failed
