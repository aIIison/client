# Checks that updating the client with scripts/install.ps1 keeps a player's own
# mods and triggers (#509): installs a fake package over a folder that holds
# them and looks for them afterwards, and that the client's own entries were
# replaced. Everything happens in a temp folder; nothing real is touched.
# Works in Windows PowerShell 5.1 and PowerShell 7.
param( )

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$installer = Join-Path $repo 'scripts/install.ps1'
$linux = [bool](Get-Variable IsLinux -ValueOnly -ErrorAction SilentlyContinue)
$boot = if ($linux) { 'p2sr' } else { 'p2sr.exe' }
$core = if ($linux) { 'p2sr_core.so' } else { 'p2sr_core.dll' }
$splash = if ($linux) { 'p2sr_splash' } else { 'p2sr_splash.exe' }
$film = if ($linux) { 'splash/film.webm' } else { 'splash/film.mp4' }

$root = Join-Path ([IO.Path]::GetTempPath()) ("p2sr_install_test_" + [guid]::NewGuid().ToString('N'))
try {
    # a package: the binaries, ui/, and one client mod and trigger set.
    $package = Join-Path $root 'package'
    foreach ($dir in 'ui', 'viewsnaps/base', 'dxvk', 'saves', 'splash', 'mods/client_mod', 'triggers') { New-Item -ItemType Directory -Force (Join-Path $package $dir) | Out-Null }
    foreach ($file in $boot, $core, 'ui/page.html', 'viewsnaps/base/m.viewsnaps.json', 'dxvk/d.txt', 'saves/s.txt', $splash, $film, 'mods/client_mod/mod.txt', 'triggers/client_set.txt') {
        Set-Content -LiteralPath (Join-Path $package $file) -Value 'new'
    }

    # an older install with the player's own mod and trigger file next to the
    # client's, a setting, and a client file the package replaces.
    $client = Join-Path $root 'client'
    foreach ($dir in 'ui', 'viewsnaps/base', 'viewsnaps/user', 'mods/player_mod', 'mods/client_mod', 'triggers') { New-Item -ItemType Directory -Force (Join-Path $client $dir) | Out-Null }
    Set-Content -LiteralPath (Join-Path $client 'mods/player_mod/mod.txt') -Value 'mine'
    Set-Content -LiteralPath (Join-Path $client 'mods/client_mod/old.txt') -Value 'old'
    Set-Content -LiteralPath (Join-Path $client 'triggers/player_set.txt') -Value 'mine'
    Set-Content -LiteralPath (Join-Path $client 'settings.cfg') -Value 'mine'
    Set-Content -LiteralPath (Join-Path $client 'ui/stale.html') -Value 'old'
    Set-Content -LiteralPath (Join-Path $client 'viewsnaps/base/stale.viewsnaps.json') -Value 'old'
    Set-Content -LiteralPath (Join-Path $client 'viewsnaps/user/mine.viewsnaps.json') -Value 'mine'

    # update it, then look at what is there.
    & $installer -Destination $client -BuildDirectory $package -NoShortcuts -KeepPlayerFiles | Out-Null

    $failures = @()
    foreach ($file in 'mods/player_mod/mod.txt', 'triggers/player_set.txt', 'viewsnaps/user/mine.viewsnaps.json', 'settings.cfg') {
        if (-not (Test-Path -LiteralPath (Join-Path $client $file))) { $failures += "the player's $file was removed" }
    }
    foreach ($file in 'mods/client_mod/mod.txt', 'triggers/client_set.txt', 'ui/page.html', 'viewsnaps/base/m.viewsnaps.json', $splash, $film, $boot) {
        if (-not (Test-Path -LiteralPath (Join-Path $client $file))) { $failures += "$file was not installed" }
    }
    foreach ($file in 'mods/client_mod/old.txt', 'ui/stale.html', 'viewsnaps/base/stale.viewsnaps.json') {
        if (Test-Path -LiteralPath (Join-Path $client $file)) { $failures += "the old $file was left behind" }
    }
    if ($linux) {
        & test -x (Join-Path $client $splash)
        if ($LASTEXITCODE -ne 0) { $failures += "$splash can't be started" }
    }
    if ($failures) { throw ($failures -join "`n") }
    Write-Host 'install keeps the player''s mods, triggers and settings: ok'
} finally {
    Remove-Item -LiteralPath $root -Recurse -Force -ErrorAction Continue
}
