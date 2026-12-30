# Starts and stops a copy of the game that never gets in the user's way
# (AGENTS.md, "Testing in the game"), for scripts that drive the game over the
# net console. Dot-source it: . (Join-Path $PSScriptRoot 'lib/game_process.ps1')
#
# Windows: scripts/lib/game_launcher.cs (the launcher scripts/game_test.ps1
# uses): on a desktop of its own that is never shown, so no window reaches
# the user's screen and none of their input reaches the game, muted, with a
# throwaway profile, so the user's own autoexec, plugins and saves are
# untouched. Linux: the same kind
# of throwaway profile (New-LinuxTestProfile) under a headless compositor
# (gamescope, else xvfb-run), so nothing reaches the user's display. Both end
# with the game they started, so a test whose game starts itself again brings
# a display of its own (Start-HiddenDisplay).
# Works in Windows PowerShell 5.1 and PowerShell 7.

. (Join-Path $PSScriptRoot 'build_folder.ps1')
. (Join-Path $PSScriptRoot 'test_settings.ps1')
. (Join-Path $PSScriptRoot 'dxvk.ps1')

# Windows PowerShell 5.1 has no $IsWindows; it only runs on Windows.
$onWindows = ($PSVersionTable.PSEdition -eq 'Desktop') -or $IsWindows

if ($onWindows) {
    if (-not ('GameLauncher' -as [type])) {
        Add-Type -Path (Join-Path $PSScriptRoot 'game_launcher.cs')
    }
    if (-not ('P2srForeground' -as [type])) {
        Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;

public static class P2srForeground {
    [DllImport("user32.dll")] static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr window, out uint processId);

    // the process that owns the user's foreground window, or 0.
    public static int ProcessId() {
        uint processId = 0;
        IntPtr window = GetForegroundWindow();
        if (window != IntPtr.Zero)
            GetWindowThreadProcessId(window, out processId);
        return (int)processId;
    }
}
'@
    }
}

# every process that is a running Portal 2: the stock game, our boot binary
# (which runs the game in its own process on Windows) and the Linux binary.
# a process that has exited already but is still listed (Windows keeps one
# whose last thread is stuck in the kernel, and it can't be killed) runs no
# game, so it doesn't count.
function Get-RunningGame {
    @(Get-Process -Name 'portal2', 'p2sr', 'portal2_linux' -ErrorAction SilentlyContinue | Where-Object {
        try { -not $_.HasExited } catch { $true }
    })
}

function Get-LinuxSteamRoots {
    foreach ($path in '.local/share/Steam', '.steam/steam', '.steam/root', 'snap/steam/common/.local/share/Steam') {
        Join-Path $HOME $path
    }
}

# Steam records the connection state and account on each line. Ignore a previous session's last sign-in.
function Test-SteamConnection([string]$Log, [datetime]$Started) {
    $line = Get-Content -LiteralPath $Log -Tail 64 -ErrorAction SilentlyContinue |
        Where-Object { $_ -match '^\[\d{4}-.*?\] \[[^\]]+, \d+, \d+\] \[U:' } |
        Select-Object -Last 1
    if (-not $line -or $line -notmatch '^\[(.{19})\] \[Logged On, .*?\] \[U:1:[1-9]\d*\]') { return $false }
    $at = [datetime]::MinValue
    return [datetime]::TryParseExact($Matches[1], 'yyyy-MM-dd HH:mm:ss', [cultureinfo]::InvariantCulture,
        [Globalization.DateTimeStyles]::None, [ref]$at) -and $at.AddSeconds(1) -gt $Started
}

function Test-LinuxSteamReady {
    foreach ($base in $HOME, (Join-Path $HOME 'snap/steam/common')) {
        $pidFile = Join-Path $base '.steam/steam.pid'
        $steamId = 0
        if (-not [int]::TryParse((Get-Content -LiteralPath $pidFile -Raw -ErrorAction SilentlyContinue), [ref]$steamId)) { continue }
        $process = Get-Process -Id $steamId -ErrorAction SilentlyContinue
        if ($process.ProcessName -ne 'steam') { continue }
        $log = Join-Path $base '.steam/steam/logs/connection_log.txt'
        if (Test-SteamConnection $log $process.StartTime) { return $true }
    }
    return $false
}

# the Portal 2 folder: $env:P2SR_GAME_ROOT, else the Steam library that has
# it. Only reads Steam's files.
function Find-GameRoot {
    if ($env:P2SR_GAME_ROOT) {
        return $env:P2SR_GAME_ROOT
    }
    $marker = if ($onWindows) { 'portal2.exe' } else { 'portal2.sh' }
    $steams = if ($onWindows) {
        @((Get-ItemProperty -LiteralPath 'HKCU:\Software\Valve\Steam' -Name SteamPath -ErrorAction SilentlyContinue).SteamPath, 'C:/Program Files (x86)/Steam')
    } else {
        Get-LinuxSteamRoots
    }
    foreach ($steam in @($steams | Where-Object { $_ })) {
        $libraries = @($steam)
        $vdf = Join-Path $steam 'steamapps/libraryfolders.vdf'
        if (Test-Path -LiteralPath $vdf) {
            foreach ($match in [regex]::Matches((Get-Content -Raw -LiteralPath $vdf), '"path"\s+"([^"]+)"')) {
                $libraries += $match.Groups[1].Value -replace '\\\\', '\'
            }
        }
        foreach ($library in $libraries) {
            $root = Join-Path $library 'steamapps/common/Portal 2'
            if (Test-Path -LiteralPath (Join-Path $root $marker)) {
                return [IO.Path]::GetFullPath($root)
            }
        }
    }
    throw 'Portal 2 was not found in the Steam libraries; pass -GameRoot or set P2SR_GAME_ROOT.'
}

# all descendants of a Linux process.
function Get-ChildProcessId([int]$ProcessId) {
    foreach ($child in @(& ps -o pid= --ppid $ProcessId 2>$null | ForEach-Object { [int]$_.Trim() })) {
        $child
        Get-ChildProcessId $child
    }
}

# the games a fast run can go beside, by their profile's folder: other -Fast
# runs of game_test.ps1 (one tick a frame, so what else runs can't change
# their results) and coop_test.ps1's two copies, which check events, not times.
# shortcut: Windows only, Linux runs one game at a time until someone measures it there.
function Get-SharingTestGame {
    if (-not $onWindows) { return @() }
    $running = @(Get-RunningGame | ForEach-Object { $_.Id })
    @(Get-CimInstance Win32_Process -Filter "Name='p2sr.exe'" | Where-Object { $running -contains $_.ProcessId -and $_.CommandLine -match 'p2sr-test[\\/](fast-test|coop-host|coop-guest)-' } | ForEach-Object { [int]$_.ProcessId })
}

# another Portal 2 (or our boot binary running it) is either the user's (never
# run beside it or touch it) or another agent's test, which ends on its own.
# Waits for it to go away, then gives up with an error so the caller skips its
# run. A fast run (-Beside) goes beside fewer than that many of those.
function Wait-NoOtherGame([int]$TimeoutSeconds = 900, [int]$Beside = 0) {
    $deadline = (Get-Date).AddSeconds($TimeoutSeconds)
    $told = $false
    while ($true) {
        $other = @(Get-RunningGame)
        if ($Beside -gt 0 -and $other.Count -gt 0) {
            $sharing = @(Get-SharingTestGame)
            if ($sharing.Count -lt $Beside) { $other = @($other | Where-Object { $sharing -notcontains $_.Id }) }
        }
        if ($other.Count -eq 0) { return }
        if ((Get-Date) -ge $deadline) {
            throw "another Portal 2 is running (pid $($other[0].Id)); not starting a second one. Run again once it has closed."
        }
        if (-not $told) {
            Write-Host "another Portal 2 is running (pid $($other[0].Id)); waiting up to $TimeoutSeconds s for it to close"
            $told = $true
        }
        Start-Sleep -Seconds $(if ($Beside -gt 0) { 1 } else { 5 })
    }
}

# the game needs a running, signed-in Steam, and Steam goes down now and then
# while games start and stop. Starts it minimised when it isn't running and
# waits until it is signed in; never stops or restarts a running Steam.
function Wait-SteamReady([int]$TimeoutSeconds = 180) {
    $running = { [bool](Get-Process -Name 'steam' -ErrorAction SilentlyContinue) }
    $signedIn = {
        if (-not $onWindows) { return Test-LinuxSteamReady }
        $active = Get-ItemProperty 'HKCU:\Software\Valve\Steam\ActiveProcess' -ErrorAction SilentlyContinue
        return [bool]($active -and $active.ActiveUser)
    }
    if ((& $running) -and (& $signedIn)) { return }
    if (-not (& $running)) {
        Write-Host 'Steam is not running; starting it minimised'
        if ($onWindows) {
            $exe = (Get-ItemProperty 'HKCU:\Software\Valve\Steam' -ErrorAction SilentlyContinue).SteamExe
            if (-not $exe -or -not (Test-Path -LiteralPath $exe)) { $exe = 'C:\Program Files (x86)\Steam\steam.exe' }
            Start-Process -FilePath $exe -ArgumentList '-silent'
        } else {
            Start-Process -FilePath 'steam' -ArgumentList '-silent'
        }
    }
    $deadline = (Get-Date).AddSeconds($TimeoutSeconds)
    while (-not ((& $running) -and (& $signedIn))) {
        if ((Get-Date) -ge $deadline) { throw "Steam isn't running and signed in after $TimeoutSeconds s; sign in to Steam and run again." }
        Start-Sleep -Seconds 2
    }
    # a Steam that just started keeps loading for a while after sign-in; a game
    # started too early asks it to start the game again.
    Start-Sleep -Seconds 10
    if (-not ((& $running) -and (& $signedIn))) { throw 'Steam exited or signed out while starting. Sign in and try again.' }
}

# the settings a background game's user data folder starts with, where they
# don't name them already, written as settings.ini and state.ini
# (scripts/lib/test_settings.ps1). A config.ini newer than settings.ini (from
# a script or a note that still writes one) gives the lines instead, so a
# reused folder takes what the run asked for. -FpsMax caps the frame rate
# (the test scripts' waits are frames). The bundled LiveSplit mod is off: it
# would connect to a LiveSplit the player has open on this computer and
# start, split and reset their timer with the test run's (#817). New versions
# are looked for only where the lines name the check's address, and community
# sets never: GitHub gives a network 60 requests an hour, and the player's own
# client finds no update once tests have used them up. The startup
# film is silent, as it plays its sound itself; under -p2sr_test it plays only
# with P2SR_STARTUP_FILM set.
# -InstantSavestates leaves the mark of a last game with them in the user
# data folder, so the boot step asks this start about them (#1218): the
# only savestates there are, never in a default start (#1019). The caller
# answers through P2SR_INSTANT_ANSWER.
function Initialize-TestConfig([string]$UserData, [int]$FpsMax = 0, [switch]$InstantSavestates) {
    New-Item -ItemType Directory -Force -Path $UserData | Out-Null
    $config = Join-Path $UserData 'config.ini'
    $settings = Join-Path $UserData 'settings.ini'
    $fromConfig = (Test-Path -LiteralPath $config) -and (-not (Test-Path -LiteralPath $settings) -or (Get-Item -LiteralPath $config).LastWriteTimeUtc -ge (Get-Item -LiteralPath $settings).LastWriteTimeUtc)
    $lines = @(if ($fromConfig) { Get-TestSettingLines ([IO.File]::ReadAllText($config)) } else { Read-TestSettings $UserData })
    if ($FpsMax -gt 0 -and -not ($lines -match '^game_options\.fps_max\s*=')) { $lines += "game_options.fps_max = $FpsMax" }
    if (-not ($lines -match '^mods\.livesplit\s*=')) { $lines += 'mods.livesplit = 0' }
    if (-not ($lines -match '^update_check\b')) { $lines += 'update_check = 0' }
    if (-not ($lines -match '^triggers_base_updates\s*=')) { $lines += 'triggers_base_updates = 0' }
    if (-not ($lines -match '^viewsnaps_base_updates\s*=')) { $lines += 'viewsnaps_base_updates = 0' }
    if (-not ($lines -match '^startup_film_volume\s*=')) { $lines += 'startup_film_volume = 0' }
    Write-TestSettings $UserData $lines
    if ($InstantSavestates) { [IO.File]::WriteAllText((Join-Path $UserData 'instant_savestates_ran'), "a test start with instant savestates`n") }
}

# Linux: a hidden display that stays until Stop-HiddenDisplay, for -Display of
# Start-BackgroundGame. Returns its Xvfb's process with the display's name.
# -Compositor: one of Find-Compositor's runs on it, which the startup film needs.
function Start-HiddenDisplay([string]$Compositor = '') {
    if (-not (Get-Command Xvfb -ErrorAction SilentlyContinue)) { throw 'Xvfb is not installed; a test that restarts the game needs a display that outlives the first one.' }
    # it takes a free display and writes the number once programs can connect, or
    # ends without one. sh drops its warnings, which would end a background job.
    $start = New-Object Diagnostics.ProcessStartInfo('sh')
    $start.RedirectStandardOutput = $true
    $start.ArgumentList.Add('-c')
    $start.ArgumentList.Add('exec Xvfb -displayfd 1 -screen 0 1280x720x24 -nolisten tcp 2> /dev/null')
    $server = [Diagnostics.Process]::Start($start)
    $number = $server.StandardOutput.ReadLine()
    if (-not $number) { throw 'Xvfb found no display to open.' }

    # it ends with its display.
    $composes = $null
    if ($Compositor) {
        $start = New-Object Diagnostics.ProcessStartInfo($Compositor)
        # picom doesn't start without a backend named, since version 12. this one needs no graphics card.
        if ((Split-Path -Leaf $Compositor) -eq 'picom') { '--backend', 'xrender' | ForEach-Object { $start.ArgumentList.Add($_) } }
        $start.Environment['DISPLAY'] = ":$number"
        $composes = [Diagnostics.Process]::Start($start)
    }

    return [pscustomobject]@{ Name = ":$number"; Server = $server; Compositor = $composes }
}

# Linux: a compositor for a hidden display; empty when none is installed.
function Find-Compositor {
    $found = Get-Command picom, xcompmgr -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($found) { $found.Source } else { '' }
}

# ends it, by the signal that lets Xvfb remove its lock file.
function Stop-HiddenDisplay($Display) {
    if ($Display.Compositor -and -not $Display.Compositor.HasExited) { & kill $Display.Compositor.Id }
    if (-not $Display.Server.HasExited) { & kill $Display.Server.Id }
    if (-not $Display.Server.WaitForExit(15000)) { Write-Warning "the hidden display $($Display.Name) (pid $($Display.Server.Id)) didn't end" }
}

# starts the game in <GameRoot> without it ever reaching the user's screen.
# -Boot is our boot binary, or empty for the stock game. Returns an object
# for the functions below; its Id is the process to measure (on Linux, found
# by Resolve-BackgroundGameProcess once the game binary runs).
function Start-BackgroundGame {
    param(
        [Parameter(Mandatory)][string]$GameRoot,
        [string]$Boot = '',
        [string[]]$ArgumentList = @(),
        [string]$Job = 'bench',
        # how long to wait for another game to close before giving up.
        [int]$WaitSeconds = 900,
        # a fast run: how many other test games it may run beside (Wait-NoOtherGame).
        [int]$Beside = 0,
        # Windows: run on the user's desktop, never shown and with its focus
        # calls blocked, instead of on a desktop of its own (the default).
        # Only for a check that needs it: a fullscreen swapchain, or a game
        # that isn't the active window.
        [switch]$SameDesktop,
        # the default now; still accepted so older callers keep working.
        [switch]$OwnDesktop,
        # Windows: a run that measures the game shows it in front, at the
        # priority a player's game has instead of a lowered one.
        [switch]$FullSpeed,
        # environment variables for the game alone (a test's own APPDATA): set
        # once Steam is up, so a Steam started here never gets them, and put
        # back as they were once the game has started.
        [hashtable]$Environment = @{},
        # a folder of the test's own copied into the game's test profile, its
        # first search path, before the game starts.
        [string]$ProfileFiles = '',
        # Linux: let the game hold the mouse of its own headless display, as a
        # player's game does (tests/game/mouse_cost.ps1).
        [switch]$HoldMouse,
        # Linux: let the game mix sounds into the dummy driver.
        [switch]$Mixer,
        # Linux: the boot binary finds the game and Steam's runtime itself.
        [switch]$FromMenu,
        # Linux: a larger gamescope output for a test that changes video modes.
        [hashtable]$GamescopeDisplay,
        # Linux: the test's own display (Start-HiddenDisplay).
        $Display = $null
    )
    # one start at a time, in turn: two that look at once don't both go, and a
    # run that needs the computer alone isn't passed by fast ones for good.
    $turn = New-Object Threading.Mutex($false, 'p2sr-test-game-start')
    try { $mine = $turn.WaitOne($WaitSeconds * 1000) } catch [Threading.AbandonedMutexException] { $mine = $true }
    if (-not $mine) { $turn.Dispose(); throw "other test games kept starting for $WaitSeconds s; run again once they are done." }
    $saved = @{}
    try {
        # a build has no DXVK of its own: it gets the one a player's client has.
        $folder = if ($Boot) { Split-Path -Parent $Boot }
        if ($folder -and -not (Test-Path -LiteralPath (Join-Path $folder 'dxvk'))) {
            Copy-BundledDxvk -Repository (Split-Path -Parent (Split-Path -Parent $PSScriptRoot)) -ClientFolder $folder
        }
        Wait-NoOtherGame $WaitSeconds $Beside
        Wait-SteamReady
        # the game's window opens on that display or not at all: SDL would try the user's Wayland session next.
        if ($Display) { $Environment = $Environment + @{ DISPLAY = $Display.Name; SDL_VIDEODRIVER = 'x11' } }
        foreach ($name in $Environment.Keys) {
            $saved[$name] = [Environment]::GetEnvironmentVariable($name)
            [Environment]::SetEnvironmentVariable($name, $Environment[$name])
        }
        return Start-GameProcess -GameRoot $GameRoot -Boot $Boot -ArgumentList $ArgumentList -Job $Job -SameDesktop:$SameDesktop -FullSpeed:$FullSpeed -ProfileFiles $ProfileFiles -HoldMouse:$HoldMouse -Mixer:$Mixer -FromMenu:$FromMenu -OwnDisplay:([bool]$Display) -GamescopeDisplay $GamescopeDisplay
    } finally {
        foreach ($name in $saved.Keys) { [Environment]::SetEnvironmentVariable($name, $saved[$name]) }
        $turn.ReleaseMutex()
        $turn.Dispose()
    }
}

# Start-BackgroundGame's launch, once Steam is up and the game's environment is set.
function Start-GameProcess([string]$GameRoot, [string]$Boot, [string[]]$ArgumentList, [string]$Job, [switch]$SameDesktop, [switch]$FullSpeed, [string]$ProfileFiles = '', [switch]$HoldMouse, [switch]$OwnDisplay, [switch]$Mixer, [switch]$FromMenu, [hashtable]$GamescopeDisplay) {
    # the game's sockets (its server, client and HLTV ports) bind to the ip
    # ConVar's address, or to every address without one (engine
    # NET_OpenSocket). -ip sets it in NET_Init, before any socket opens (+ip
    # would come too late). Bound to loopback only, a test copy never asks
    # Windows Firewall for access; otherwise every build folder's p2sr.exe is
    # a new program and prompts the player.
    $ArgumentList = @($ArgumentList) + @('-ip', '127.0.0.1')
    # a game that never has focus would yield the CPU every frame; the
    # client's no_focus_sleep row (#563), turned on by its launch switch, keeps
    # it at full speed. Its data folder is the run's own, never the player's;
    # the stock game ignores the switch.
    $ArgumentList = @($ArgumentList) + @('-p2sr_no_focus_sleep')
    # no file transfers with a server or its guests: a server can push
    # custom files (maps, materials, sprays) that the game then parses, the
    # path a 2026-12 Source exploit warning points at. The game runs
    # config.cfg again after autoexec.cfg and these commands, so the archived
    # cl_ pair holds only because the test profile's read-only config.cfg
    # saves it (game_launcher.cs, New-LinuxTestProfile).
    $ArgumentList = @($ArgumentList) + @('+cl_allowdownload', '0', '+cl_allowupload', '0', '+sv_allowdownload', '0', '+sv_allowupload', '0')
    # what Steam sets for the game; without it the stock game outside Steam
    # asks Steam to start it again. The child inherits it.
    $env:SteamAppId = '620'
    $env:SteamGameId = '620'
    Remove-StaleTestFolders
    if ($onWindows) {
        # the launcher starts "<Boot>" "<game>\portal2.exe" <arguments>, which
        # for the stock game is portal2.exe with its own path as one extra,
        # ignored argument.
        $program = if ($Boot) { $Boot } else { Join-Path $GameRoot 'portal2.exe' }
        $id = [GameLauncher]::Launch($GameRoot, $program, $Job, [string[]]$ArgumentList, (-not $SameDesktop), $ProfileFiles, [bool]$FullSpeed)
        return [pscustomobject]@{ Id = $id; Root = $id; Profile = Join-Path (Get-TestProfileRoot $Job) 'portal2' }
    }

    $profileFolder = New-LinuxTestProfile -GameRoot $GameRoot -Job $Job -ProfileFiles $ProfileFiles
    # Steam's scout runtime, the one Portal 2 runs in. Steam has moved it into
    # the SteamLinuxRuntime tool; its old place is now a stub that runs the
    # game on the host's libraries.
    $runtime = Get-LinuxSteamRoots | ForEach-Object {
        Join-Path $_ 'steamapps/common/SteamLinuxRuntime/steam-runtime/run.sh'
        Join-Path $_ 'ubuntu12_32/steam-runtime/run.sh'
    } | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
    if (-not $runtime) { Remove-TestProfile $Job; throw "Steam's Linux runtime (SteamLinuxRuntime) isn't installed; install it in Steam." }
    if (-not $Mixer) { $ArgumentList = @('-nosound') + $ArgumentList }
    $program = if (-not $FromMenu) { @($runtime, (Join-Path $GameRoot 'portal2.sh')) }
    $window = @('-windowed', '-w', '640', '-h', '360') + $(if (-not $HoldMouse) { @('-nomousegrab') })
    $command = @($program) + @('-game', $profileFolder, '-novid', '-condebug') + $window + $ArgumentList
    if ($Boot) {
        $command = @($Boot) + $command
    }
    if (-not $OwnDisplay) {
        if (Get-Command gamescope -ErrorAction SilentlyContinue) {
            $width = 640
            $height = 360
            if ($GamescopeDisplay) {
                $width = [int]$GamescopeDisplay.Width
                $height = [int]$GamescopeDisplay.Height
            }
            $command = @('gamescope', '--backend', 'headless', '-W', $width, '-H', $height, '--') + $command
        } elseif (Get-Command xvfb-run -ErrorAction SilentlyContinue) {
            $command = @('xvfb-run', '-a') + $command
        } else {
            Remove-TestProfile $Job
            throw 'Neither gamescope nor xvfb-run is installed; the game would show on screen.'
        }
    }
    $env:SDL_AUDIODRIVER = 'dummy'
    # DXVK would write its log into the game folder; a run that keeps its
    # logs (game_test.ps1, the latency bench's present mode) names a folder.
    if (-not $env:DXVK_LOG_PATH) { $env:DXVK_LOG_PATH = 'none' }
    # what the launchers and the game print goes into the test profile: a warning of theirs would end a
    # background job that runs this (Start-Job). the shell opens the file, as PowerShell's own redirection
    # ends with the first process, and a game that starts itself again prints on.
    $env:P2SR_TEST_PRINTED = Join-Path $profileFolder 'printed.txt'
    $redirect = '"exec \"$@\" > \"$P2SR_TEST_PRINTED\" 2>&1"'
    # Start-Process joins the arguments with spaces, so one with a space
    # ("Portal 2") is quoted to stay one argument.
    $arguments = @('-c', $redirect, 'sh') + @($command | ForEach-Object { if ($_ -match '\s') { '"' + $_ + '"' } else { $_ } })
    $wrapper = Start-Process -FilePath 'sh' -ArgumentList $arguments -PassThru
    return [pscustomobject]@{ Id = 0; Root = $wrapper.Id; Profile = $profileFolder; Job = $Job }
}

# the folder holding a run's test profile: <temp>/p2sr-test/<job>, the same
# place game_launcher.cs uses on Windows.
function Get-TestProfileRoot([string]$Job) {
    return Join-Path (Join-Path ([IO.Path]::GetTempPath()) 'p2sr-test') $Job
}

# the folders and files these scripts make in the temp folder.
$staleTestNames = '^(p2sr(-test-[a-z-]+|-coop-(host|guest)|-viewsnaps(-first)?)-([0-9a-f]{8}|[0-9a-f]{32})|p2sr-partner-(runs|off-recording)-\d{8}-\d{6}|p2sr_install_test_[0-9a-f]{32}|p2sr-savestate-loop-[0-9a-f]{32}\.cfg|p2sr-saves-seen-[0-9a-f]{32}\.txt)~?$'

# every file, folder and link in a folder; a link is listed, never followed.
function Get-EntryNoFollow([IO.DirectoryInfo]$Folder) {
    foreach ($entry in $Folder.GetFileSystemInfos()) {
        $entry
        if (($entry -is [IO.DirectoryInfo]) -and -not ($entry.Attributes -band [IO.FileAttributes]::ReparsePoint)) { Get-EntryNoFollow $entry }
    }
}

# removes what ended runs left behind: those folders and files, and the game
# profiles in p2sr-test, once nothing in them changed for a day. never through
# a link, and never one a process still has open.
function Remove-StaleTestFolders([string]$Temp = [IO.Path]::GetTempPath()) {
    $old = [DateTime]::UtcNow.AddDays(-1)
    $items = @(Get-ChildItem -LiteralPath $Temp -Force -ErrorAction SilentlyContinue | Where-Object { $_.Name -cmatch $staleTestNames })
    $profiles = Get-Item -LiteralPath (Join-Path $Temp 'p2sr-test') -Force -ErrorAction SilentlyContinue
    if ($profiles -and -not ($profiles.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        $items += @(Get-ChildItem -LiteralPath $profiles.FullName -Directory -Force -ErrorAction SilentlyContinue | Where-Object { $_.Name -cmatch '^[a-z-]+-[0-9a-f]{8}(-asked)?~?$' })
    }
    foreach ($item in $items) {
        if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) { continue }
        # the newest write anywhere in it.
        $newest = $item.LastWriteTimeUtc
        try {
            if ($item.PSIsContainer) {
                foreach ($entry in Get-EntryNoFollow $item) { if ($entry.LastWriteTimeUtc -gt $newest) { $newest = $entry.LastWriteTimeUtc } }
            }
        } catch { continue }
        if ($newest -ge $old) { continue }
        # Windows renames a folder only while nothing in it is open, so this
        # leaves one in use whole.
        $path = $item.FullName.TrimEnd('~') + '~'
        if ($item.FullName -ne $path) {
            try { if ($item.PSIsContainer) { [IO.Directory]::Move($item.FullName, $path) } else { [IO.File]::Move($item.FullName, $path) } } catch { continue }
        }
        try {
            if ($item.PSIsContainer) {
                # a profile's read-only config.cfg (game_launcher.cs); only that
                # one, as its workshop maps are hard links to the install's files.
                $config = Join-Path $path 'portal2/cfg/config.cfg'
                if (Test-Path -LiteralPath $config) { [IO.File]::SetAttributes($config, [IO.FileAttributes]::Normal) }
                # the links first, each alone: .NET Framework's recursive delete
                # fails on a junction.
                foreach ($entry in Get-EntryNoFollow (New-Object IO.DirectoryInfo($path))) {
                    if ($entry.Attributes -band [IO.FileAttributes]::ReparsePoint) { $entry.Delete() }
                }
                [IO.Directory]::Delete($path, $true)
            } else {
                [IO.File]::Delete($path)
            }
        } catch {
            # another run's clean-up may have been faster.
            if (Test-Path -LiteralPath $path) { Write-Warning "couldn't remove the old test folder $path`: $($_.Exception.Message)" }
        }
    }
}

# Linux: the game's own profile for one run (#868), as game_launcher.cs makes
# it on Windows, so the run writes nothing into the install and the player's
# Steam Cloud config is neither loaded nor written:
# - gameinfo.txt mounts the install's folders by absolute path after the
#   profile, which is the first search path and so the one the game writes to;
# - cfg/autoexec.cfg runs instead of the player's (no sound, mic or mouse);
# - cfg/config.cfg is read-only: the engine's startup copy from Steam Cloud
#   can't open it, and its config writer refuses it before copying it into
#   the cloud (docs/re/cloud_config.md, the Linux engine.so is the same);
# - workshop maps are hard links, or the menu downloads every subscribed map,
#   and the sound cache is a copy, or the game rebuilds it at startup;
# - the coop items' list is a copy: the game reads it only from its own folder,
#   and crashes in coop when an item the player wears isn't in it.
# Returns the profile folder (the -game argument). The engine lowercases the
# paths it opens, so the temp folder must be all lowercase (/tmp is).
function New-LinuxTestProfile([string]$GameRoot, [string]$Job, [string]$ProfileFiles) {
    $GameRoot = [IO.Path]::GetFullPath($GameRoot)
    # never create a profile (and the folders above it) for something that isn't an install
    if (-not (Test-Path -LiteralPath (Join-Path $GameRoot 'portal2.sh'))) { throw "no portal2.sh in $GameRoot" }
    $folder = Join-Path (Get-TestProfileRoot $Job) 'portal2'
    if ($folder -cne $folder.ToLowerInvariant()) { throw "the test profile's path $folder must be all lowercase; set TMPDIR to a lowercase folder." }
    Remove-TestProfile $Job
    $cfg = Join-Path $folder 'cfg'
    New-Item -ItemType Directory -Force -Path $cfg | Out-Null
    $paths = @('portal2_dlc2', 'portal2_dlc1', 'portal2') | ForEach-Object { "`t`t`tGame`t""$(Join-Path $GameRoot $_)""" }
    $gameInfo = @('"GameInfo"', '{', "`tgame`t""PORTAL 2""", "`ttitle`t""PORTAL 2""", "`tFileSystem", "`t{", "`t`tSteamAppId`t620",
        "`t`tSearchPaths", "`t`t{", "`t`t`tGame`t|gameinfo_path|.") + $paths + @("`t`t}", "`t}", '}')
    [IO.File]::WriteAllText((Join-Path $folder 'gameinfo.txt'), ($gameInfo -join "`n") + "`n")
    [IO.File]::WriteAllText((Join-Path $cfg 'autoexec.cfg'), "volume 0`nvoice_enable 0`ncl_mouseenable 0`n")
    $config = Join-Path $cfg 'config.cfg'
    # a test that starts the game twice brings the first start's own.
    if ($ProfileFiles) {
        if (-not (Test-Path -LiteralPath $ProfileFiles -PathType Container)) { Remove-TestProfile $Job; throw "no profile files in $ProfileFiles" }
        Copy-Item -Path (Join-Path $ProfileFiles '*') -Destination $folder -Recurse -Force
    }
    if (-not (Test-Path -LiteralPath $config)) { [IO.File]::WriteAllText($config, "cl_allowdownload 0`ncl_allowupload 0`n") }
    & chmod 0444 $config
    if ($LASTEXITCODE -ne 0) { Remove-TestProfile $Job; throw "couldn't make $config read-only" }

    $workshop = Join-Path $GameRoot 'portal2/maps/workshop'
    if (Test-Path -LiteralPath $workshop -PathType Container) {
        $maps = Join-Path $folder 'maps'
        New-Item -ItemType Directory -Force -Path $maps | Out-Null
        & cp -al $workshop $maps 2>$null
        if ($LASTEXITCODE -ne 0) {
            # hard links need the profile on the install's file system; without them
            # the menu downloads the subscribed maps into the profile, never the install.
            Write-Warning "the workshop maps couldn't be linked into the test profile (another file system?); the game may download them"
            Remove-Item -LiteralPath (Join-Path $maps 'workshop') -Recurse -Force -ErrorAction SilentlyContinue
        }
    }
    $soundCache = Join-Path $GameRoot 'portal2/maps/soundcache/_master.cache'
    if (Test-Path -LiteralPath $soundCache) {
        New-Item -ItemType Directory -Force -Path (Join-Path $folder 'maps/soundcache') | Out-Null
        Copy-Item -LiteralPath $soundCache -Destination (Join-Path $folder 'maps/soundcache/_master.cache')
    }
    $items = Join-Path $GameRoot 'portal2_dlc1/scripts/items/items_game.txt'
    if (Test-Path -LiteralPath $items) {
        New-Item -ItemType Directory -Force -Path (Join-Path $folder 'scripts/items') | Out-Null
        Copy-Item -LiteralPath $items -Destination (Join-Path $folder 'scripts/items/items_game.txt')
    }
    return $folder
}

# Linux: deletes a run's test profile, and the p2sr-test folder once empty.
function Remove-TestProfile([string]$Job) {
    $root = Get-TestProfileRoot $Job
    if (Test-Path -LiteralPath $root) { Remove-Item -LiteralPath $root -Recurse -Force -ErrorAction Continue }
    $parent = Split-Path -Parent $root
    if ((Test-Path -LiteralPath $parent) -and -not (Get-ChildItem -LiteralPath $parent -Force)) { Remove-Item -LiteralPath $parent -Force -ErrorAction SilentlyContinue }
}

# Linux: the game binary under the compositor, once it runs.
function Resolve-BackgroundGameProcess($Game) {
    if (-not $Game.Id) {
        foreach ($child in @(Get-ChildProcessId $Game.Root)) {
            if ((Get-Process -Id $child -ErrorAction SilentlyContinue).ProcessName -eq 'portal2_linux') {
                $Game.Id = $child
            }
        }
    }
    return $Game.Id
}

# why the launcher ended the game for reaching the user's desktop (a visible
# window there, or their foreground), or $null. Windows only.
function Get-BackgroundGameIntrusion($Game) {
    if ($onWindows) {
        return [GameLauncher]::Intrusion($Game.Root)
    }
    return $null
}

function Test-BackgroundGameRunning($Game) {
    if ($onWindows) {
        return [GameLauncher]::Running($Game.Root)
    }
    # the game can outlive the compositor it was started under, and holds its demos until it is gone.
    $ids = @($Game.Root, (Resolve-BackgroundGameProcess $Game)) | Where-Object { $_ }
    return [bool](Get-Process -Id $ids -ErrorAction SilentlyContinue)
}

# ends only what Start-BackgroundGame started. The game is ended, not quit:
# quitting makes the engine write its config and other files on the way out.
function Stop-BackgroundGame($Game) {
    if ($onWindows) {
        if (-not [GameLauncher]::Finish($Game.Root)) { Write-Warning "the test game (pid $($Game.Root)) didn't let go of its files; a later run removes what stays in $([IO.Path]::GetTempPath())" }
        return
    }
    $ids = @(Get-ChildProcessId $Game.Root) + $Game.Root + $Game.Id | Where-Object { $_ } | Select-Object -Unique
    foreach ($id in $ids) {
        Stop-Process -Id $id -Force -ErrorAction SilentlyContinue
    }
    # the profile once the game has let go of its files.
    foreach ($id in $ids) {
        Wait-Process -Id $id -Timeout 15 -ErrorAction SilentlyContinue
    }
    Remove-TestProfile $Game.Job
}

# the process owning the user's foreground window (Windows), or 0.
function Get-ForegroundProcessId {
    if ($onWindows) {
        return [P2srForeground]::ProcessId()
    }
    return 0
}
