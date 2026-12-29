# Checks the Windows setup (scripts/setup.iss, #1986) on the client folder that
# scripts/package.ps1 packed last: it takes over an older install, stays out of
# the game's folder, leaves a running client alone, and its uninstaller removes
# everything, also what an update by the client itself added. The setup it makes
# has another name, so the client installed on this PC isn't touched; it shows
# no window. The release workflow runs it. Works in Windows PowerShell 5.1 and
# PowerShell 7.
param(
    # also check the desktop shortcut, which is on the real desktop for a moment.
    [switch]$Desktop
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'lib/inno.ps1')

$repo = Split-Path -Parent $PSScriptRoot
$stage = Join-Path $repo '.tools/package-stage'
if (-not (Test-Path -LiteralPath (Join-Path $stage 'p2sr.exe'))) { throw 'There is no packed client; run scripts/package.ps1 first.' }

$name = 'P2SR Client Test'
$entry = "HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\${name}_is1"
$menu = Join-Path ([Environment]::GetFolderPath('Programs')) $name
$desktopShortcut = Join-Path ([Environment]::GetFolderPath('Desktop')) "$name.lnk"

$root = Join-Path ([IO.Path]::GetTempPath()) ('p2sr_setup_test_' + [guid]::NewGuid().ToString('N'))
$setup = Join-Path $root 'setup.exe'
$client = Join-Path $root 'client'
$uninstaller = Join-Path $client 'unins000.exe'
$running = $null
$failures = @()

function Assert-That([bool]$Condition, [string]$Problem) {
    if (-not $Condition) { $script:failures += $Problem }
}

function New-TestFile([string]$Path) {
    New-Item -ItemType Directory -Force (Split-Path -Parent $Path) | Out-Null
    Set-Content -LiteralPath $Path -Value 'old'
}

# runs the setup or the uninstaller without a window; its exit code comes back.
function Invoke-Silently([string]$Program, [string[]]$Arguments = @()) {
    $all = @('/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART') + $Arguments
    return (Start-Process -FilePath $Program -ArgumentList $all -PassThru -Wait).ExitCode
}

function Install-Test([string]$Folder) {
    $tasks = if ($Desktop) { 'desktop' } else { '' }
    return Invoke-Silently $setup "/DIR=`"$Folder`"", "/TASKS=`"$tasks`""
}

try {
    New-Item -ItemType Directory -Force $root | Out-Null
    New-Setup $repo $stage '1.2.3-test' $setup $name

    # nothing goes into the game's folder.
    $game = Join-Path $root 'game'
    New-TestFile (Join-Path $game 'portal2.exe')
    Assert-That ((Install-Test (Join-Path $game 'client')) -ne 0) 'the setup installed into the game folder'
    Assert-That (-not (Test-Path -LiteralPath (Join-Path $game 'client'))) 'the refused setup left files in the game folder'

    # an older install made from the zip, whose client runs: the setup leaves it alone.
    $stale = 'ui/stale.html', 'triggers/base/stale.triggers.json', 'update/staged.txt', 'Uninstall.cmd'
    foreach ($file in $stale) { New-TestFile (Join-Path $client $file) }
    New-TestFile (Join-Path $client 'p2sr.exe')
    New-TestFile (Join-Path $menu "Uninstall $name.lnk")

    $running = [IO.File]::Open((Join-Path $client 'p2sr.exe'), 'Open', 'Read', 'Read')
    Assert-That ((Install-Test $client) -ne 0) 'the setup replaced a client that was running'
    Assert-That (Test-Path -LiteralPath (Join-Path $client 'ui/stale.html')) 'the refused setup removed files'
    $running.Close()

    # with the game closed, the setup takes the older install over.
    Assert-That ((Install-Test $client) -eq 0) 'the setup failed'
    foreach ($file in $stale) {
        Assert-That (-not (Test-Path -LiteralPath (Join-Path $client $file))) "the old $file was left behind"
    }
    foreach ($file in Get-ChildItem -LiteralPath $stage -Recurse -File) {
        $path = $file.FullName.Substring((Resolve-Path -LiteralPath $stage).Path.Length + 1)
        if ($path -in 'Install.cmd', 'install.ps1') { continue }
        $installed = Join-Path $client $path
        $same = (Test-Path -LiteralPath $installed) -and
            (Get-FileHash -LiteralPath $installed).Hash -eq (Get-FileHash -LiteralPath $file.FullName).Hash
        Assert-That $same "$path wasn't installed"
    }

    # the shortcuts, and the entry in Windows' list of apps.
    $shell = New-Object -ComObject WScript.Shell
    foreach ($shortcut in "$name.lnk", "$name (safe mode).lnk", "Uninstall $name.lnk") {
        Assert-That (Test-Path -LiteralPath (Join-Path $menu $shortcut)) "$shortcut isn't in the Start menu"
    }
    $safe = $shell.CreateShortcut((Join-Path $menu "$name (safe mode).lnk"))
    Assert-That ($safe.TargetPath -eq (Join-Path $client 'p2sr.exe') -and $safe.Arguments -eq '-p2sr_safe') "the safe mode shortcut starts $($safe.TargetPath) $($safe.Arguments)"
    Assert-That ((Test-Path -LiteralPath $desktopShortcut) -eq [bool]$Desktop) 'the desktop shortcut is wrong'

    # the running game's app ID (src/os/taskbar_windows.cpp): only the client's own shortcut has it.
    $items = (New-Object -ComObject Shell.Application).Namespace($menu)
    $appId = $items.ParseName("$name.lnk").ExtendedProperty('System.AppUserModel.ID')
    $safeId = $items.ParseName("$name (safe mode).lnk").ExtendedProperty('System.AppUserModel.ID')
    Assert-That ($appId -eq 'P2SR.Client' -and -not $safeId) "the shortcuts have the app IDs '$appId' and '$safeId'"

    $app = Get-ItemProperty -LiteralPath $entry
    Assert-That ($app.DisplayName -eq $name) "the list of apps says $($app.DisplayName)"
    Assert-That (-not ($app.PSObject.Properties.Name -contains 'DisplayVersion')) 'the list of apps has a version, which the client''s own updates would make wrong'

    # the uninstaller leaves a running client alone too.
    $running = [IO.File]::Open((Join-Path $client 'p2sr.exe'), 'Open', 'Read', 'Read')
    Invoke-Silently $uninstaller | Out-Null
    Assert-That (Test-Path -LiteralPath (Join-Path $client 'p2sr_core.dll')) 'the uninstaller removed a client that was running'
    $running.Close()

    # what an update by the client itself adds goes with the rest.
    foreach ($file in 'install.ps1', 'ui/new.html', 'mods/new/mod.json', 'splash/new.mp4', 'update/backup/p2sr.exe') { New-TestFile (Join-Path $client $file) }
    Assert-That ((Invoke-Silently $uninstaller) -eq 0) 'the uninstaller failed'

    # the uninstaller deletes itself last, from a copy that outlives it for a moment.
    for ($try = 0; $try -lt 50 -and (Test-Path -LiteralPath $client); ++$try) { Start-Sleep -Milliseconds 100 }
    foreach ($path in $client, $menu, $entry, $desktopShortcut) {
        Assert-That (-not (Test-Path -LiteralPath $path)) "$path was left after uninstalling"
    }

    if ($failures) { throw ($failures -join "`n") }
    Write-Host 'the setup installs, takes over and uninstalls: ok'
} finally {
    # after a failure, the test's install may still be there.
    if ($running) { $running.Close() }
    if (Test-Path -LiteralPath $uninstaller) { Invoke-Silently $uninstaller | Out-Null }
    if (Test-Path -LiteralPath $menu) { Remove-Item -LiteralPath $menu -Recurse -Force }
    Remove-Item -LiteralPath $root -Recurse -Force -ErrorAction Continue
}
