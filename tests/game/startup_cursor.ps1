#!/usr/bin/env pwsh
# The mouse cursor over the startup film and in the menu after it, on Windows (docs/re/frontend.md, "Windows' own loading
# cursor"). Starts the game hidden with the film, looks at the film's cursor from outside, and reads the menu's from the
# p2sr_status the game writes every second.
# Exit code 0 when every check passed, 2 when it can't run.
#
#   powershell -File tests/game/startup_cursor.ps1
param(
    [string]$Build = '',
    [string]$Game = '',
    [int]$TimeoutSeconds = 60
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/game_process.ps1')
. (Join-Path $repo 'scripts/lib/test_checks.ps1')
if (-not $onWindows) { Write-Host 'this test is for Windows: menu_cursor.ps1 is the one for Linux'; exit 2 }

if (-not $Build) { $Build = Get-BuildFolder }
if (-not $Game) { $Game = Find-GameRoot }
$boot = (Resolve-Path -LiteralPath (Join-Path $Build 'p2sr.exe')).Path
if (-not (Test-Path -LiteralPath (Join-Path $Build 'splash/film.mp4'))) {
    Write-Host "the startup film isn't in $Build\splash"
    exit 2
}

# each call runs on a thread of its own, on the hidden game's desktop.
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
using System.Threading;

public static class HiddenCursor {
    [UnmanagedFunctionPointer(CallingConvention.Winapi, CharSet = CharSet.Unicode)]
    delegate bool DesktopFound(string name, IntPtr context);

    [DllImport("user32.dll")] static extern IntPtr GetProcessWindowStation();
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern bool EnumDesktopsW(IntPtr station, DesktopFound found, IntPtr context);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern IntPtr OpenDesktopW(string name, int flags, bool inherit, uint access);
    [DllImport("user32.dll")] static extern bool SetThreadDesktop(IntPtr desktop);
    [DllImport("user32.dll")] static extern bool CloseDesktop(IntPtr desktop);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern IntPtr FindWindowW(string type, string title);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr window);
    [DllImport("user32.dll")] static extern IntPtr GetWindow(IntPtr window, uint which);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr window, IntPtr process);
    [DllImport("kernel32.dll")] static extern uint GetCurrentThreadId();
    [DllImport("user32.dll")] static extern bool AttachThreadInput(uint thread, uint to, bool attach);
    [DllImport("user32.dll")] static extern int ShowCursor(bool show);
    [DllImport("user32.dll")] static extern IntPtr SendMessageW(IntPtr window, uint message, IntPtr wparam, IntPtr lparam);

    const uint AllAccess = 0x10000000, Owner = 4, SetCursorMessage = 0x20;
    static readonly IntPtr OverClientArea = (IntPtr)(0x200 << 16 | 1);

    static T OnDesktop<T>(string prefix, Func<T> work) {
        string name = null;
        EnumDesktopsW(GetProcessWindowStation(), (found, context) => { if (found.StartsWith(prefix)) name = found; return true; }, IntPtr.Zero);

        T result = default(T);
        if (name == null) return result;

        Thread thread = new Thread(() => {
            IntPtr desktop = OpenDesktopW(name, 0, false, AllAccess);
            if (desktop != IntPtr.Zero && SetThreadDesktop(desktop)) result = work();
            CloseDesktop(desktop);
        });
        thread.Start();
        thread.Join();
        return result;
    }

    // "none", "film", or "owned" once it belongs to the game's window.
    public static string Film(string prefix, string type) {
        return OnDesktop(prefix, () => {
            IntPtr window = FindWindowW(type, null);
            if (window == IntPtr.Zero || !IsWindowVisible(window)) return "none";
            return GetWindow(window, Owner) != IntPtr.Zero ? "owned" : "film";
        }) ?? "none";
    }

    // whether a window's cursor is hidden. attached to the window's thread, ours shares its cursor. afterwards Windows gives
    // the window the loading cursor, as when any other program did this.
    public static bool Hidden(string prefix, string type) {
        return OnDesktop(prefix, () => {
            uint own = GetCurrentThreadId(), other = GetWindowThreadProcessId(FindWindowW(type, null), IntPtr.Zero);
            if (!AttachThreadInput(own, other, true)) return false;

            ShowCursor(true);
            bool hidden = ShowCursor(false) < 0;
            AttachThreadInput(own, other, false);
            return hidden;
        });
    }

    // Windows asks a window for its cursor, as it does when the mouse moves over it.
    public static bool Ask(string prefix, string type) {
        return OnDesktop(prefix, () => {
            IntPtr window = FindWindowW(type, null);
            SendMessageW(window, SetCursorMessage, window, OverClientArea);
            return true;
        });
    }
}
'@

$filmWindow = 'P2SRSplash'
$gameWindow = 'Valve001'
$job = 'startup-cursor-' + [guid]::NewGuid().ToString('N').Substring(0, 8)
$desktop = "p2sr-$job"
$data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-data-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Force -Path $data | Out-Null
Initialize-TestConfig -UserData $data -FpsMax 60
$script = Join-Path $data 'status.cfg'
$steps = @('p2sr_wait_seconds 1', 'p2sr_status') * (3 * $TimeoutSeconds) + 'p2sr_pass'
Set-Content -LiteralPath $script -Value $steps -Encoding ASCII

$failed = $false
$started = $null

# waits until the film is as asked. false when it took too long or the game ended.
function Wait-Film([string]$State) {
    $deadline = (Get-Date).AddSeconds($TimeoutSeconds)
    while ((Get-Date) -lt $deadline -and (Get-Process -Id $started.Id -ErrorAction SilentlyContinue)) {
        if ([HiddenCursor]::Film($desktop, $filmWindow) -eq $State) { return $true }
        Start-Sleep -Milliseconds 100
    }
    $false
}

# the menu's cursor in the next p2sr_status but one, which is wholly from after this call.
function Read-MenuCursor {
    $known = (Get-MenuCursors).Count
    $deadline = (Get-Date).AddSeconds($TimeoutSeconds)
    while ((Get-Date) -lt $deadline) {
        Start-Sleep -Milliseconds 200
        $now = Get-MenuCursors
        if ($now.Count -ge $known + 2) { return $now[-1] }
    }
    'not said'
}

# every cursor the game has said so far. its console log is open in the game, so it is read shared.
function Get-MenuCursors {
    $file = [IO.File]::Open((Join-Path $started.Profile 'console.log'), 'Open', 'Read', 'ReadWrite, Delete')
    $reader = New-Object IO.StreamReader $file
    $text = $reader.ReadToEnd()
    $reader.Dispose()
    , @([regex]::Matches($text, 'menu cursor: .*Windows: (\w+)') | ForEach-Object { $_.Groups[1].Value })
}

try {
    $started = Start-BackgroundGame -GameRoot $Game -Boot $boot -ArgumentList @('-p2sr_data', $data, '-p2sr_test', $script) `
        -Job $job -Environment @{ P2SR_STARTUP_FILM = '1' }

    Test-Check 'the film plays over the game''s window' (Wait-Film 'owned') ''
    Test-Check 'no cursor over the film, whatever the game sets' ([HiddenCursor]::Hidden($desktop, $filmWindow)) ''

    Test-Check 'the film ends' (Wait-Film 'none') ''
    $cursor = Read-MenuCursor
    Test-Check 'the menu has the arrow after the film' ($cursor -eq 'arrow') $cursor

    # what an overlay or a launcher does to it.
    [void][HiddenCursor]::Hidden($desktop, $gameWindow)
    $cursor = Read-MenuCursor
    Test-Check 'another program leaves the loading cursor in the menu' ($cursor -eq 'loading') $cursor

    [void][HiddenCursor]::Ask($desktop, $gameWindow)
    $cursor = Read-MenuCursor
    Test-Check 'the arrow is back as soon as the mouse moves' ($cursor -eq 'arrow') $cursor
} finally {
    if ($started) { Stop-BackgroundGame $started }
    Remove-Item -Recurse -Force -LiteralPath $data -ErrorAction Continue
}

if ($failed) { exit 1 }
