# Starts and stops a copy of the game that never gets in the user's way
# (AGENTS.md, "Testing in the game"), for scripts that drive the game over the
# net console. Dot-source it: . (Join-Path $PSScriptRoot 'lib/game_process.ps1')
#
# Windows: scripts/lib/game_launcher.cs (the launcher scripts/game_test.ps1
# uses): hidden, muted, never focused, with a throwaway profile, so the
# user's own autoexec, plugins and saves are untouched. Linux: a headless
# compositor (gamescope, else xvfb-run), so nothing reaches the user's display.
# Works in Windows PowerShell 5.1 and PowerShell 7.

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
        @((Join-Path $HOME '.local/share/Steam'), (Join-Path $HOME '.steam/steam'))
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

# one game at a time: another Portal 2 (or our boot binary running it) is either
# the user's (never run beside it or touch it) or another agent's test, which
# ends on its own. Waits for it to go away, then gives up with an error so the
# caller skips its run.
function Wait-NoOtherGame([int]$TimeoutSeconds = 900) {
    $deadline = (Get-Date).AddSeconds($TimeoutSeconds)
    $told = $false
    while ($true) {
        $other = Get-RunningGame
        if (-not $other) { return }
        if ((Get-Date) -ge $deadline) {
            throw "another Portal 2 is running (pid $($other[0].Id)); not starting a second one. Run again once it has closed."
        }
        if (-not $told) {
            Write-Host "another Portal 2 is running (pid $($other[0].Id)); waiting up to $TimeoutSeconds s for it to close"
            $told = $true
        }
        Start-Sleep -Seconds 5
    }
}

# the game needs a running, signed-in Steam, and Steam goes down now and then
# while games start and stop. Starts it minimised when it isn't running and
# waits until it is signed in; never stops or restarts a running Steam.
function Wait-SteamReady([int]$TimeoutSeconds = 180) {
    $running = { [bool](Get-Process -Name 'steam' -ErrorAction SilentlyContinue) }
    $signedIn = {
        if (-not $onWindows) { return $true }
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
}

# the settings a background game's own config.ini starts with, where the file
# doesn't name them already. -FpsMax caps the frame rate (the test scripts'
# waits are frames). The bundled LiveSplit mod is off: it would connect to a
# LiveSplit the player has open on this computer and start, split and reset
# their timer with the test run's (#817).
function Initialize-TestConfig([string]$UserData, [int]$FpsMax = 0) {
    New-Item -ItemType Directory -Force -Path $UserData | Out-Null
    $config = Join-Path $UserData 'config.ini'
    $settings = if (Test-Path -LiteralPath $config) { [IO.File]::ReadAllText($config).TrimEnd() } else { 'version = 2' }
    $lines = @($settings)
    if ($FpsMax -gt 0 -and $settings -notmatch '(?m)^game_options\.fps_max') { $lines += "game_options.fps_max = $FpsMax" }
    if ($settings -notmatch '(?m)^mods\.livesplit') { $lines += 'mods.livesplit = 0' }
    [IO.File]::WriteAllText($config, ($lines -join "`n") + "`n")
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
        # Windows: run on a desktop of its own instead of the user's, where the
        # game is the active window and doesn't throttle itself (benchmarks).
        [switch]$OwnDesktop,
        # environment variables for the game alone (a test's own APPDATA): set
        # once Steam is up, so a Steam started here never gets them, and put
        # back as they were once the game has started.
        [hashtable]$Environment = @{},
        # Windows: a folder of the test's own copied into the game's test
        # profile, its first search path, before the game starts.
        [string]$ProfileFiles = ''
    )
    Wait-NoOtherGame $WaitSeconds
    Wait-SteamReady
    $saved = @{}
    foreach ($name in $Environment.Keys) {
        $saved[$name] = [Environment]::GetEnvironmentVariable($name)
        [Environment]::SetEnvironmentVariable($name, $Environment[$name])
    }
    try {
        return Start-GameProcess -GameRoot $GameRoot -Boot $Boot -ArgumentList $ArgumentList -Job $Job -OwnDesktop:$OwnDesktop -ProfileFiles $ProfileFiles
    } finally {
        foreach ($name in $saved.Keys) { [Environment]::SetEnvironmentVariable($name, $saved[$name]) }
    }
}

# Start-BackgroundGame's launch, once Steam is up and the game's environment is set.
function Start-GameProcess([string]$GameRoot, [string]$Boot, [string[]]$ArgumentList, [string]$Job, [switch]$OwnDesktop, [string]$ProfileFiles = '') {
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
    # cl_ pair holds only where config.cfg saves it: on Windows the test
    # profile's read-only config.cfg (game_launcher.cs); on Linux, where the run uses
    # the install's own profile, only when that config.cfg has them at 0.
    $ArgumentList = @($ArgumentList) + @('+cl_allowdownload', '0', '+cl_allowupload', '0', '+sv_allowdownload', '0', '+sv_allowupload', '0')
    # what Steam sets for the game; without it the stock game outside Steam
    # asks Steam to start it again. The child inherits it.
    $env:SteamAppId = '620'
    $env:SteamGameId = '620'
    if ($onWindows) {
        # the launcher starts "<Boot>" "<game>\portal2.exe" <arguments>, which
        # for the stock game is portal2.exe with its own path as one extra,
        # ignored argument.
        $program = if ($Boot) { $Boot } else { Join-Path $GameRoot 'portal2.exe' }
        $id = [GameLauncher]::Launch($GameRoot, $program, $Job, [string[]]$ArgumentList, [bool]$OwnDesktop, $ProfileFiles)
        return [pscustomobject]@{ Id = $id; Root = $id }
    }

    # a Linux run uses the install's own profile (#868): nothing may be copied into it.
    if ($ProfileFiles) { throw 'Profile files need a test profile of its own, which Linux runs lack (#868).' }
    $runtime = Join-Path $HOME '.local/share/Steam/ubuntu12_32/steam-runtime/run.sh'
    $command = @($runtime, (Join-Path $GameRoot 'portal2.sh'), '-game', 'portal2', '-nosound', '-windowed',
        '-w', '640', '-h', '360', '-nomousegrab') + $ArgumentList
    if ($Boot) {
        $command = @($Boot) + $command
    }
    if (Get-Command gamescope -ErrorAction SilentlyContinue) {
        $command = @('gamescope', '--backend', 'headless', '-W', '640', '-H', '360', '--') + $command
    } elseif (Get-Command xvfb-run -ErrorAction SilentlyContinue) {
        $command = @('xvfb-run', '-a') + $command
    } else {
        throw 'Neither gamescope nor xvfb-run is installed; the game would show on screen.'
    }
    $env:SDL_AUDIODRIVER = 'dummy'
    # DXVK would write its log into the game folder.
    $env:DXVK_LOG_PATH = 'none'
    $wrapper = Start-Process -FilePath $command[0] -ArgumentList $command[1..($command.Length - 1)] -PassThru
    return [pscustomobject]@{ Id = 0; Root = $wrapper.Id }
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

function Test-BackgroundGameRunning($Game) {
    if ($onWindows) {
        return [GameLauncher]::Running($Game.Root)
    }
    return [bool](Get-Process -Id $Game.Root -ErrorAction SilentlyContinue)
}

# ends only what Start-BackgroundGame started. The game is ended, not quit:
# quitting makes the engine write its config and other files on the way out.
function Stop-BackgroundGame($Game) {
    if ($onWindows) {
        [GameLauncher]::Finish($Game.Root) | Out-Null
        return
    }
    foreach ($id in @(Get-ChildProcessId $Game.Root) + $Game.Root) {
        Stop-Process -Id $id -Force -ErrorAction SilentlyContinue
    }
}

# the process owning the user's foreground window (Windows), or 0.
function Get-ForegroundProcessId {
    if ($onWindows) {
        return [P2srForeground]::ProcessId()
    }
    return 0
}
