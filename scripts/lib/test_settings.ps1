# The settings a test's user data folder starts with, written the way the
# client keeps them (src/data/config_file.h): settings.ini (version 3) and
# state.ini (version 1). Dot-source it: . (Join-Path $repo 'scripts/lib/test_settings.ps1')
# Works in Windows PowerShell 5.1 and PowerShell 7.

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
# leftover "version = 2" line ignored): all of them go to settings.ini, where
# the client reads any name, and state.ini is left empty; the client's first
# save moves the values it marks as state (setting_store_t::state) there, so
# no list here has to follow the code. a config.ini from an earlier run is
# deleted, so the client reads exactly these whatever the folder held.
function Write-TestSettings([string]$UserData, $Lines) {
    New-Item -ItemType Directory -Force -Path $UserData | Out-Null
    $settings = @('version = 3', '') + @(Get-TestSettingLines (@($Lines) -join "`n"))
    [IO.File]::WriteAllText((Join-Path $UserData 'settings.ini'), ($settings -join "`n") + "`n")
    [IO.File]::WriteAllText((Join-Path $UserData 'state.ini'), "version = 1`n")
    Remove-Item -LiteralPath (Join-Path $UserData 'config.ini') -Force -ErrorAction SilentlyContinue
}
