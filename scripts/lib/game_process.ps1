# Starts and stops a copy of the game that never gets in the user's way
# (AGENTS.md, "Testing in the game"). Dot-source it: . (Join-Path $PSScriptRoot 'lib/game_process.ps1')
#
# Windows: the game runs on a desktop of its own that is never switched to, so
# its window can't be seen, activated or take the cursor, whatever the game
# does with it. Linux: the game runs inside a headless compositor (gamescope),
# so nothing reaches the user's display.
# Works in Windows PowerShell 5.1 and PowerShell 7.

if (-not $IsLinux -and -not ('P2srHiddenDesktop' -as [type])) {
    Add-Type -TypeDefinition @'
using System;
using System.ComponentModel;
using System.Runtime.InteropServices;
using System.Text;

public static class P2srHiddenDesktop {
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    struct StartupInfo {
        public int cb;
        public string lpReserved;
        public string lpDesktop;
        public string lpTitle;
        public int dwX, dwY, dwXSize, dwYSize, dwXCountChars, dwYCountChars, dwFillAttribute, dwFlags;
        public short wShowWindow, cbReserved2;
        public IntPtr lpReserved2, hStdInput, hStdOutput, hStdError;
    }

    [StructLayout(LayoutKind.Sequential)]
    struct ProcessInformation {
        public IntPtr hProcess, hThread;
        public int dwProcessId, dwThreadId;
    }

    [DllImport("user32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    static extern IntPtr CreateDesktopW(string name, IntPtr device, IntPtr mode, uint flags, uint access, IntPtr attributes);

    [DllImport("user32.dll", SetLastError = true)]
    static extern bool CloseDesktop(IntPtr desktop);

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    static extern bool CreateProcessW(string application, StringBuilder commandLine, IntPtr processAttributes,
        IntPtr threadAttributes, bool inheritHandles, uint flags, IntPtr environment, string directory,
        ref StartupInfo startup, out ProcessInformation information);

    [DllImport("kernel32.dll")]
    static extern bool CloseHandle(IntPtr handle);

    [DllImport("user32.dll")]
    static extern IntPtr GetForegroundWindow();

    [DllImport("user32.dll")]
    static extern uint GetWindowThreadProcessId(IntPtr window, out uint processId);

    // a desktop in this process's window station. it is never switched to, so
    // nothing on it is shown or gets input.
    public static IntPtr Create(string name) {
        const uint all = 0x10000000;  // GENERIC_ALL
        IntPtr desktop = CreateDesktopW(name, IntPtr.Zero, IntPtr.Zero, 0, all, IntPtr.Zero);
        if (desktop == IntPtr.Zero)
            throw new Win32Exception(Marshal.GetLastWin32Error(), "CreateDesktop failed");
        return desktop;
    }

    public static void Close(IntPtr desktop) {
        if (desktop != IntPtr.Zero)
            CloseDesktop(desktop);
    }

    // starts the program on that desktop, shown without activation, and
    // returns its process id.
    public static int Start(string desktop, string application, string commandLine, string directory, short show) {
        StartupInfo startup = new StartupInfo();
        startup.cb = Marshal.SizeOf(typeof(StartupInfo));
        startup.lpDesktop = desktop;
        startup.dwFlags = 0x1;  // STARTF_USESHOWWINDOW
        startup.wShowWindow = show;
        ProcessInformation information;
        const uint unicodeEnvironment = 0x400;  // CREATE_UNICODE_ENVIRONMENT
        if (!CreateProcessW(application, new StringBuilder(commandLine), IntPtr.Zero, IntPtr.Zero, false,
                unicodeEnvironment, IntPtr.Zero, directory, ref startup, out information))
            throw new Win32Exception(Marshal.GetLastWin32Error(), "CreateProcess failed for " + application);
        CloseHandle(information.hThread);
        CloseHandle(information.hProcess);
        return information.dwProcessId;
    }

    // the process that owns the user's foreground window, or 0.
    public static int ForegroundProcessId() {
        uint processId;
        IntPtr window = GetForegroundWindow();
        if (window == IntPtr.Zero)
            return 0;
        GetWindowThreadProcessId(window, out processId);
        return (int)processId;
    }
}
'@
}

# every process that is a running Portal 2: the stock game, our boot binary
# (which runs the game in its own process on Windows) and the Linux binary.
function Get-RunningGame {
    @(Get-Process -Name 'portal2', 'p2sr', 'portal2_linux' -ErrorAction SilentlyContinue)
}

# the Portal 2 folder: $env:P2SR_GAME_ROOT, else the Steam library that has
# it. Only reads Steam's files.
function Find-GameRoot {
    $marker = if ($IsLinux) { 'portal2.sh' } else { 'portal2.exe' }
    if ($env:P2SR_GAME_ROOT) {
        return $env:P2SR_GAME_ROOT
    }
    $steams = if ($IsLinux) {
        @((Join-Path $HOME '.steam/steam'), (Join-Path $HOME '.local/share/Steam'))
    } else {
        @((Get-ItemProperty -LiteralPath 'HKCU:\Software\Valve\Steam' -Name SteamPath -ErrorAction SilentlyContinue).SteamPath)
    }
    foreach ($steam in @($steams | Where-Object { $_ })) {
        $libraries = @($steam)
        $vdf = Join-Path $steam 'steamapps/libraryfolders.vdf'
        if (Test-Path -LiteralPath $vdf) {
            $libraries += @([regex]::Matches((Get-Content -Raw -LiteralPath $vdf), '"path"\s+"([^"]+)"') |
                ForEach-Object { $_.Groups[1].Value.Replace('\\', '\') })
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

# quotes one argument the way CommandLineToArgvW and the MSVC runtime read it.
function ConvertTo-CommandLineArgument([string]$Value) {
    if ($Value -and $Value -notmatch '[\s"]') {
        return $Value
    }
    $text = [Text.StringBuilder]::new('"')
    $slashes = 0
    foreach ($character in $Value.ToCharArray()) {
        if ($character -eq '\') {
            ++$slashes
            continue
        }
        if ($character -eq '"') {
            [void]$text.Append([char]'\', 2 * $slashes + 1)
        } elseif ($slashes) {
            [void]$text.Append([char]'\', $slashes)
        }
        $slashes = 0
        [void]$text.Append($character)
    }
    [void]$text.Append([char]'\', 2 * $slashes)
    [void]$text.Append('"')
    return $text.ToString()
}

# all descendants of a Linux process, children first.
function Get-ChildProcessId([int]$ProcessId) {
    $children = @(& ps -o pid= --ppid $ProcessId 2>$null | ForEach-Object { [int]$_.Trim() })
    foreach ($child in $children) {
        $child
        Get-ChildProcessId $child
    }
}

# starts the game without it ever reaching the user's screen. -Environment
# adds variables for the game only. Returns an object for Stop-BackgroundGame;
# its Id is the process to measure (on Linux, found later by
# Resolve-BackgroundGameProcess once the game binary runs).
function Start-BackgroundGame {
    param(
        [Parameter(Mandatory)][string]$FilePath,
        [string[]]$ArgumentList = @(),
        [Parameter(Mandatory)][string]$WorkingDirectory,
        [hashtable]$Environment = @{},
        # Linux: the compositor command line the game runs under.
        [string[]]$Compositor = @('gamescope', '--backend', 'headless', '-W', '640', '-H', '360', '--')
    )

    # the child inherits this process's environment, so the variables are set
    # for the start and put back right after.
    $saved = @{}
    foreach ($name in $Environment.Keys) {
        $saved[$name] = [Environment]::GetEnvironmentVariable($name)
        [Environment]::SetEnvironmentVariable($name, [string]$Environment[$name])
    }
    try {
        if ($IsLinux) {
            if (-not (Get-Command $Compositor[0] -ErrorAction SilentlyContinue)) {
                throw "$($Compositor[0]) is missing; the game must run under a headless compositor so it never reaches the user's display (docs/benchmarking.md)."
            }
            $arguments = @($Compositor | Select-Object -Skip 1) + @($FilePath) + $ArgumentList
            $wrapper = Start-Process -FilePath $Compositor[0] -ArgumentList $arguments -WorkingDirectory $WorkingDirectory -PassThru
            return [pscustomobject]@{ Id = 0; Root = $wrapper.Id; Desktop = [IntPtr]::Zero }
        }

        $name = 'p2sr-' + [Guid]::NewGuid().ToString('N').Substring(0, 12)
        $desktop = [P2srHiddenDesktop]::Create($name)
        try {
            $line = (@($FilePath) + $ArgumentList | ForEach-Object { ConvertTo-CommandLineArgument $_ }) -join ' '
            # SW_SHOWNOACTIVATE: shown on its own desktop, never activated.
            $id = [P2srHiddenDesktop]::Start($name, $FilePath, $line, $WorkingDirectory, 4)
        } catch {
            [P2srHiddenDesktop]::Close($desktop)
            throw
        }
        return [pscustomobject]@{ Id = $id; Root = $id; Desktop = $desktop }
    } finally {
        foreach ($name in $saved.Keys) {
            [Environment]::SetEnvironmentVariable($name, $saved[$name])
        }
    }
}

# Linux: the game binary under the compositor, once it runs. Windows: the
# process that was started.
function Resolve-BackgroundGameProcess($Game) {
    if (-not $IsLinux -or $Game.Id) {
        return $Game.Id
    }
    foreach ($child in @(Get-ChildProcessId $Game.Root)) {
        $process = Get-Process -Id $child -ErrorAction SilentlyContinue
        if ($process -and $process.ProcessName -eq 'portal2_linux') {
            $Game.Id = $child
            return $child
        }
    }
    return 0
}

function Test-BackgroundGameRunning($Game) {
    return [bool](Get-Process -Id $Game.Root -ErrorAction SilentlyContinue)
}

# stops only the processes this script started: the game (and on Linux the
# compositor and everything under it), after giving it time to quit on its
# own. -Quit is a script block that asks the game to quit, e.g. over the net
# console; a window on another desktop can't be closed with CloseMainWindow.
function Stop-BackgroundGame {
    param(
        [Parameter(Mandatory)]$Game,
        [scriptblock]$Quit = $null,
        [ValidateRange(1, 60)][int]$GraceSeconds = 10
    )
    try {
        $ids = @($Game.Root)
        if ($IsLinux) {
            $ids = @(Get-ChildProcessId $Game.Root) + $ids
        }
        if ($Quit -and (Get-Process -Id $Game.Root -ErrorAction SilentlyContinue)) {
            try { & $Quit } catch { }
            $deadline = (Get-Date).AddSeconds($GraceSeconds)
            while ((Get-Process -Id $Game.Root -ErrorAction SilentlyContinue) -and (Get-Date) -lt $deadline) {
                [Threading.Thread]::Sleep(200)
            }
        }
        foreach ($id in $ids) {
            Stop-Process -Id $id -Force -ErrorAction SilentlyContinue
        }
        $deadline = (Get-Date).AddSeconds($GraceSeconds)
        while ((@($ids | Where-Object { Get-Process -Id $_ -ErrorAction SilentlyContinue })).Count -and (Get-Date) -lt $deadline) {
            [Threading.Thread]::Sleep(100)
        }
        if ((@($ids | Where-Object { Get-Process -Id $_ -ErrorAction SilentlyContinue })).Count) {
            throw "The game process $($Game.Root) did not exit."
        }
    } finally {
        if (-not $IsLinux) {
            [P2srHiddenDesktop]::Close($Game.Desktop)
            $Game.Desktop = [IntPtr]::Zero
        }
    }
}

# the process owning the user's foreground window (Windows), or 0. A game on
# its own desktop can never be it; checking proves that.
function Get-ForegroundProcessId {
    if ($IsLinux) {
        return 0
    }
    return [P2srHiddenDesktop]::ForegroundProcessId()
}

# waits until no Portal 2 is running, so a run never shares the machine with
# another agent's or the user's game. Returns false on timeout.
function Wait-NoRunningGame([int]$TimeoutSeconds, [int]$PollSeconds = 15) {
    $deadline = (Get-Date).AddSeconds($TimeoutSeconds)
    $said = $false
    while ($true) {
        $running = Get-RunningGame
        if (-not $running.Count) {
            return $true
        }
        if ((Get-Date) -ge $deadline) {
            return $false
        }
        if (-not $said) {
            Write-Host "Portal 2 is already running ($(($running | ForEach-Object { "$($_.ProcessName) $($_.Id)" }) -join ', ')); waiting for it to close."
            $said = $true
        }
        [Threading.Thread]::Sleep($PollSeconds * 1000)
    }
}
