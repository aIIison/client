# What the game tests share: their checks, and how they read the log, a demo's report and a map.
# Dot-source it: . (Join-Path $repo 'scripts/lib/test_checks.ps1')
# Works in Windows PowerShell 5.1 and PowerShell 7.

# prints whether the check passed, and why not when it failed. a failure sets the test's $failed.
function Test-Check([string]$Name, [bool]$Passed, [string]$Detail) {
    if ($Passed) { Write-Host "ok: $Name" } else { Write-Host "FAIL: $Name ($Detail)"; $script:failed = $true }
}

# the same for a check with a reading that is worth seeing when it passed too.
function Test-Reading([string]$Name, [bool]$Passed, [string]$Reading) {
    $shown = if ($Reading) { " ($Reading)" } else { '' }
    if ($Passed) { Write-Host "ok: $Name$shown" } else { Write-Host "FAIL: $Name$shown"; $script:failed = $true }
}

# the lines between two markers.
function Get-Between([string[]]$Lines, [string]$From, [string]$To) {
    $at = [array]::IndexOf($Lines, $From)
    $end = [array]::IndexOf($Lines, $To)
    if ($at -lt 0 -or $end -le $at) { return '' }
    return ($Lines[($at + 1)..($end - 1)] -join "`n")
}

# the first match of the pattern behind the marker; null when either isn't in the log.
function Get-After([string]$Log, [string]$Marker, [string]$Pattern) {
    $at = $Log.IndexOf($Marker)
    if ($at -lt 0) { return $null }
    $match = [regex]::Match($Log.Substring($at), $Pattern)
    if ($match.Success) { $match } else { $null }
}

# what the pattern's first group holds, for each line that matches.
function Get-Matches([string[]]$Lines, [string]$Pattern) {
    return , @(
        $Lines |
            ForEach-Object { [regex]::Match($_, $Pattern) } |
            Where-Object Success |
            ForEach-Object { $_.Groups[1].Value }
    )
}

# demo_validator's lines on a demo; $LASTEXITCODE is 0 when it passed and 1 when it didn't.
function Get-DemoReport([string]$Validator, [string]$Demo) {
    $report = @(& $Validator --allow-development --report $Demo | ForEach-Object { "$_" })
    if ($LASTEXITCODE -notin 0, 1) { throw "demo_validator ended with exit code $LASTEXITCODE on $Demo" }
    return $report
}

# whether both players start in this map. its entities, a text, are the first part the file's header names: where it
# starts and how long it is, after the magic number and the version.
function Test-CoopMap([string]$Path) {
    $reader = New-Object IO.BinaryReader ([IO.File]::OpenRead($Path))
    try {
        $reader.BaseStream.Position = 8
        $start = $reader.ReadInt32()
        $length = $reader.ReadInt32()
        $reader.BaseStream.Position = $start
        $entities = [Text.Encoding]::ASCII.GetString($reader.ReadBytes($length))
    } finally {
        $reader.Dispose()
    }
    return $entities -match 'info_coop_spawn'
}
