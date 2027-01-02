#!/usr/bin/env pwsh
# Runs one in-game check without getting in the way of whoever uses this
# computer: starts Portal 2 through the boot binary with -p2sr_test <script>,
# on a desktop of its own that is never shown and gets no input (Windows) or
# under a headless compositor (Linux), muted, waits for the result the client writes to its log, and closes the
# game it started. Exit code 0 on PASS, 1 on FAIL or timeout, 2 when the run
# couldn't start, 3 when the build has no test mode. See docs/testing.md.
#
#   pwsh scripts/game_test.ps1 -Script tests/game/smoke.cfg
param(
    [Parameter(Mandatory = $true)][string]$Script,
    [string]$Build = '',
    [string]$Game = '',
    [int]$TimeoutSeconds = 300,
    # keep the run's user data folder (logs) for a look afterwards
    [switch]$KeepData,
    # use this user data folder instead of a new one, and keep it: two runs
    # that share it check what lasts across a game restart. a folder of the
    # test's own, never the player's.
    [string]$DataFolder = '',
    # run the way a player does: the build installed into a folder of its own
    # (scripts/install.ps1) and started without -p2sr_data, so the client
    # picks its default user data folder. APPDATA (XDG_DATA_HOME on Linux)
    # points the game alone at this run's folder, which then holds the client
    # in client/ and its user data in "P2SR Client/" (p2sr-client/ on Linux).
    [switch]$Installed,
    # more of the client's switches for this run, e.g. -p2sr_safe
    [string[]]$ExtraArguments = @(),
    # start with instant savestates, which every savestate needs; a default
    # start has none of their hooks (#1019). The boot step's question after
    # a game with them (#1218) is answered with them.
    [switch]$InstantSavestates,
    # the answer to that question when it comes up without
    # -InstantSavestates (a run after a restart with them): a hidden run
    # never waits on the dialog. 'without' unless given.
    [ValidateSet('with', 'without')][string]$InstantAnswer = 'without',
    # a folder of the test's own copied into the game's test profile, its
    # first search path, before the game starts (a plugin's addons/*.vdf,
    # tests/game/plugin_block.ps1)
    [string]$ProfileFiles = '',
    # Windows: run on the user's desktop, never shown and with the game's
    # focus calls blocked, instead of on a desktop of its own. Only for a
    # check that needs it (exclusive fullscreen, an unfocused game); the
    # game is ended if a window of it ever shows there.
    [switch]$SameDesktop,
    # Windows: for a run that measures frames. the game runs in front of everything at the priority a player's game
    # has: lowered, as it is without this, it draws about a third fewer of them.
    [switch]$FullSpeed,
    # from the script's level_start on, every frame is one server tick and
    # the frame rate isn't capped, so a map plays as fast as this computer
    # draws it, and p2sr_wait_seconds counts game time. never more than one
    # tick a frame, unlike host_timescale: what the client does once a frame
    # still happens on every tick. for a script that starts a map in
    # practice mode (sv_cheats is on there) and waits for its level_start.
    # up to six fast runs go beside each other; any other run goes alone.
    [switch]$Fast,
    # Linux: size of gamescope's output when testing display modes. The game still starts at 640x360.
    [hashtable]$GamescopeDisplay,
    # Linux: let the game hold the mouse of its own headless display, as a
    # player's game does (tests/game/menu_cursor.ps1).
    [switch]$HoldMouse,
    # Linux: run the mixer for sound tests. SDL still sends the output to its dummy driver.
    [switch]$Mixer,
    # Linux: start p2sr as the applications menu does, with switches alone, so that it finds the game and Steam's
    # runtime itself (tests/game/voice_line.ps1).
    [switch]$FromMenu,
    # Linux: a compositor on the hidden display, picom or xcompmgr, which the startup film needs.
    [switch]$Composited,
    # the default: a desktop of its own that is never shown. Processes the
    # boot binary starts (an updated p2sr.exe, tests/game/auto_update.ps1)
    # stay on it too. Still accepted so older callers keep working.
    [switch]$OwnDesktop
)

$ErrorActionPreference = 'Stop'

# Windows PowerShell 5.1 has no $IsWindows; it only runs on Windows.
$onWindows = ($PSVersionTable.PSEdition -eq 'Desktop') -or $IsWindows
$repo = Split-Path -Parent $PSScriptRoot

# Find-GameRoot and the background launch, shared with scripts/bench.ps1.
. (Join-Path $PSScriptRoot 'lib/game_process.ps1')

$scriptPath = (Resolve-Path -LiteralPath $Script).Path
if (-not $Build) { $Build = Get-BuildFolder }

$bootName = if ($onWindows) { 'p2sr.exe' } else { 'p2sr' }
$boot = Join-Path $Build $bootName
if (-not (Test-Path -LiteralPath $boot)) { Write-Error "no boot binary at $boot; run scripts/build.ps1 first." -ErrorAction Continue; exit 2 }
if (-not $Game) { try { $Game = Find-GameRoot } catch { Write-Error 'Portal 2 not found; pass -Game <folder>.' -ErrorAction Continue; exit 2 } }

# the client's user data for this run only: its log holds the result, and
# the player's own data folder is never touched.
if ($DataFolder) {
    $KeepData = $true
    $runFolder = $DataFolder
} else {
    $runFolder = Join-Path ([IO.Path]::GetTempPath()) ("p2sr-test-data-" + [guid]::NewGuid().ToString('N'))
}

New-Item -ItemType Directory -Force -Path $runFolder | Out-Null
$runFolder = (Resolve-Path -LiteralPath $runFolder).Path
$gameEnvironment = @{}

# an installed run starts the installed copy; its data folder is under the run's.
if ($Installed) {
    $client = Join-Path $runFolder 'client'
    & (Join-Path $PSScriptRoot 'install.ps1') -Destination $client -BuildDirectory $Build -NoShortcuts | Out-Null
    $boot = Join-Path $client $bootName
    if ($onWindows) {
        $gameEnvironment.APPDATA = $runFolder
        $data = Join-Path $runFolder 'P2SR Client'
    } else {
        $gameEnvironment.XDG_DATA_HOME = $runFolder
        $data = Join-Path $runFolder 'p2sr-client'
    }
} else {
    $data = $runFolder
}

New-Item -ItemType Directory -Force -Path (Join-Path $data 'logs') | Out-Null

# a copy of the script that uncaps the frame rate from level_start on.
if ($Fast) {
    $text = [IO.File]::ReadAllText($scriptPath)
    $levelStart = '(?m)^p2sr_wait_event level_start[^\r\n]*'
    if ($text -notmatch $levelStart) { Write-Error "-Fast needs a script that waits for level_start: $Script" -ErrorAction Continue; exit 2 }
    $text = [regex]::Replace($text, $levelStart, "`$0`nfps_max 0`nmat_vsync 0`nhost_framerate 0.01666667")
    $text = [regex]::Replace($text, '(?m)^p2sr_wait_seconds ([\d.]+)', { param($wait) 'p2sr_wait ' + [math]::Ceiling(60 * [double]::Parse($wait.Groups[1].Value, [Globalization.CultureInfo]::InvariantCulture)) })
    $scriptPath = Join-Path $runFolder 'fast_test.cfg'
    [IO.File]::WriteAllText($scriptPath, $text)
}

# the scripts' waits are frames: 60 of them a second, unless the test's own
# settings name a rate, so that a wait lasts as long on every computer.
Initialize-TestConfig -UserData $data -FpsMax 60 -InstantSavestates:$InstantSavestates
$gameEnvironment.P2SR_INSTANT_ANSWER = if ($InstantSavestates) { 'with' } else { $InstantAnswer }

# DXVK's own log (its version, the device it picked) goes with the client's,
# never into the game folder.
$gameEnvironment.DXVK_LOG_PATH = (Resolve-Path -LiteralPath (Join-Path $data 'logs')).Path
$log = Join-Path $data 'logs/test.log'

# a reused folder holds the last run's result; this run writes its own.
Remove-Item -LiteralPath $log -Force -ErrorAction SilentlyContinue

# the game's command line and job name.
$gameArgs = if ($Installed) { @('-p2sr_test', $scriptPath) } else { @('-p2sr_data', $data, '-p2sr_test', $scriptPath) }
$gameArgs += $ExtraArguments

# a profile folder of its own, so two runs on one machine never delete each other's.
$job = $(if ($Fast) { 'fast-test-' } else { 'game-test-' }) + [guid]::NewGuid().ToString('N').Substring(0, 8)

$started = $null
$display = $null
$result = $null
try {
    try {
        if ($Composited -and -not $onWindows) {
            $compositor = Find-Compositor
            if (-not $compositor) { throw 'Neither picom nor xcompmgr is installed; the startup film has nothing to show it.' }
            $display = Start-HiddenDisplay $compositor
        }
        $started = Start-BackgroundGame -GameRoot $Game -Boot $boot -ArgumentList $gameArgs -Job $job -Beside $(if ($Fast) { 6 } else { 0 }) -Environment $gameEnvironment -ProfileFiles $ProfileFiles -SameDesktop:$SameDesktop -FullSpeed:$FullSpeed -HoldMouse:$HoldMouse -Mixer:$Mixer -FromMenu:$FromMenu -Display $display -GamescopeDisplay $GamescopeDisplay
    } catch {
        Write-Error $_.Exception.Message -ErrorAction Continue
        exit 2
    }
    Write-Host "started Portal 2 (pid $($started.Root)), $(if ($FullSpeed -and $onWindows) { 'in front' } elseif ($SameDesktop) { 'hidden on your desktop' } else { 'on a desktop of its own' }) and muted"

    # wait for the result line, the game's end or the timeout.
    $deadline = (Get-Date).AddSeconds($TimeoutSeconds)
    while ((Get-Date) -lt $deadline) {
        if (Test-Path -LiteralPath $log) {
            $lines = Get-Content -LiteralPath $log
            $final = $lines | Where-Object { $_ -match '\[p2sr\] test (PASS|FAIL)' } | Select-Object -Last 1
            if ($final) { $result = $final; break }
        }
        $intrusion = Get-BackgroundGameIntrusion $started
        if ($intrusion) { $result = "ended: $intrusion"; break }
        $running = Test-BackgroundGameRunning $started
        if (-not $running) {
            Start-Sleep -Milliseconds 500
            $last = if (Test-Path -LiteralPath $log) { Get-Content -LiteralPath $log | Select-Object -Last 1 }
            $result = if ($last) { $last } else { 'the game ended before its test began' }
            break
        }
        Start-Sleep -Milliseconds 500
    }
} finally {
    # only the game this script started, then its profile and data.
    if ($started) {
        # the game's own console log (-condebug) from the test profile, with -KeepData.
        $console = Join-Path $started.Profile 'console.log'
        if ($KeepData -and (Test-Path -LiteralPath $console)) { Copy-Item -LiteralPath $console -Destination (Join-Path $data 'logs/console.log') }

        # what the script's own `record` left in the game's folder, with -KeepData.
        $recorded = @(Get-ChildItem -LiteralPath $started.Profile -Filter '*.dem*' -File)
        if ($KeepData -and $recorded) {
            $kept = New-Item -ItemType Directory -Force -Path (Join-Path $data 'recorded')
            $recorded | Copy-Item -Destination $kept.FullName
        }

        # the profile's copy of the sound cache: for a player the game would have written its own folder.
        $cache = 'maps/soundcache/_master.cache'
        $times = @((Join-Path $Game "portal2/$cache"), (Join-Path $started.Profile $cache)) | ForEach-Object { (Get-Item -LiteralPath $_ -ErrorAction SilentlyContinue).LastWriteTimeUtc }
        if ($times[0] -ne $times[1]) { Write-Host "the game rewrote its sound cache, $cache" }
    }
    if ($started) { Stop-BackgroundGame $started }
    if ($display) { Stop-HiddenDisplay $display }
    if (Test-Path -LiteralPath $log) { Get-Content -LiteralPath $log | ForEach-Object { Write-Host "  $_" } }
    if ($KeepData) { Write-Host "user data kept in $data" } else { Remove-Item -LiteralPath $runFolder -Recurse -Force -ErrorAction Continue }
}

if ($result -match '\[p2sr\] test PASS') { Write-Host 'PASS'; exit 0 }
if ($result -match 'this build has no test mode') { Write-Host $result; exit 3 }
if ($result) { Write-Host "FAIL: $result" } else { Write-Host "FAIL: no result within $TimeoutSeconds seconds" }
exit 1
