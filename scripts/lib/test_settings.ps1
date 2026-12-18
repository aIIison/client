# The settings a test's user data folder starts with, written the way the
# client keeps them (src/data/config_file.h): settings.ini (version 3) and
# state.ini (version 1). Dot-source it: . (Join-Path $repo 'scripts/lib/test_settings.ps1')
# Works in Windows PowerShell 5.1 and PowerShell 7.

# the names the client marks as state (setting_store_t::state); they go to
# state.ini. One left in settings.ini still reads: the client moves it.
$script:TestStateSettings = @(
    'cm.board_tab', 'cm.browsed_chamber', 'coop.starred_friends', 'leaderboards.imported', 'leaderboards.steam_id',
    'livesplit_import.folder', 'livesplit_import.imported_at', 'menu.import_offered', 'menu.last_chamber',
    'practice.challenge_mode', 'practice.last_map', 'practice.with_partner'
)

# the "name = value" and "name @ place = value" lines of a settings text,
# config.ini's or settings.ini's: comments, version and section lines dropped.
function Get-TestSettingLines([string]$Text) {
    return @(($Text -split "`r?`n") | ForEach-Object { $_.Trim() } | Where-Object { $_ -match '^[A-Za-z0-9_.-]+\s*(@[^=]*)?=' -and $_ -notmatch '^version\s*=' })
}

# the lines of the folder's settings: settings.ini plus state.ini's, with
# state.ini's section put back in front of each name. empty without settings.ini.
function Read-TestSettings([string]$UserData) {
    $settings = Join-Path $UserData 'settings.ini'
    if (-not (Test-Path -LiteralPath $settings)) { return @() }
    $lines = @(Get-TestSettingLines ([IO.File]::ReadAllText($settings)))
    $state = Join-Path $UserData 'state.ini'
    if (Test-Path -LiteralPath $state) {
        $section = 'client'
        foreach ($line in ([IO.File]::ReadAllText($state) -split "`r?`n")) {
            $line = $line.Trim()
            if ($line -match '^\[(.+)\]$') { $section = $Matches[1] }
            elseif ($line -match '^[A-Za-z0-9_.-]+\s*=' -and $line -notmatch '^version\s*=') {
                $lines += $(if ($section -eq 'client') { $line } else { "$section.$line" })
            }
        }
    }
    return $lines
}

# replaces the folder's settings with these lines (a text or an array, a
# leftover "version = 2" line ignored): settings.ini and state.ini are
# written, and a config.ini from an earlier run is deleted, so the client
# reads exactly these whatever the folder held.
function Write-TestSettings([string]$UserData, $Lines) {
    New-Item -ItemType Directory -Force -Path $UserData | Out-Null
    $settings = @('version = 3', '')
    $sections = [ordered]@{ }
    foreach ($line in (Get-TestSettingLines (@($Lines) -join "`n"))) {
        $name = ($line -split '[\s@=]', 2)[0]
        if ($script:TestStateSettings -notcontains $name) { $settings += $line; continue }
        $dot = $name.IndexOf('.')
        $section = $name.Substring(0, $dot)
        if (-not $sections.Contains($section)) { $sections[$section] = @() }
        $sections[$section] += $line.Substring($dot + 1)
    }
    $state = @('version = 1')
    foreach ($section in $sections.Keys) { $state += @('', "[$section]") + $sections[$section] }
    [IO.File]::WriteAllText((Join-Path $UserData 'settings.ini'), ($settings -join "`n") + "`n")
    [IO.File]::WriteAllText((Join-Path $UserData 'state.ini'), ($state -join "`n") + "`n")
    Remove-Item -LiteralPath (Join-Path $UserData 'config.ini') -Force -ErrorAction SilentlyContinue
}
