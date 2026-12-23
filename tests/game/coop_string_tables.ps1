#!/usr/bin/env pwsh
# The string tables of an online coop host over instant savestate loads (
# docs/re/savestates_online.md): runs coop_string_tables_host.cfg and
# coop_string_tables_guest.cfg as two hidden copies through scripts/coop_test.ps1,
# then compares what both games print: every entry of the host's tables has the
# same number on the guest, and both have the same entities. Exit code 0 when
# every check passed. Windows only for now.
#
#   pwsh tests/game/coop_string_tables.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$arguments = @{
    HostScript            = Join-Path $PSScriptRoot 'coop_string_tables_host.cfg'
    GuestScript           = Join-Path $PSScriptRoot 'coop_string_tables_guest.cfg'
    HostInstantSavestates = $true
    KeepData              = $true
}
if ($Build) { $arguments.Build = $Build }
if ($Game) { $arguments.Game = $Game }
$output = & (Join-Path $repo 'scripts/coop_test.ps1') @arguments 6>&1 | ForEach-Object { "$_" }
$passed = $LASTEXITCODE -eq 0
$output | ForEach-Object { Write-Host $_ }

# the last run's folders; a run that started over left its own before them.
$folders = @{}
foreach ($line in $output) {
    if ($line -match '^(host|guest) user data kept in (.+)$') { $folders[$Matches[1]] = $Matches[2] }
}
if (-not $passed) {
    Write-Host "FAIL: the two games' own test failed"
    exit 1
}
$hostLines = @(Get-Content -LiteralPath (Join-Path $folders.host 'logs/console.log') -Encoding UTF8)
$guestLines = @(Get-Content -LiteralPath (Join-Path $folders.guest 'logs/console.log') -Encoding UTF8)

$failed = $false
function Test-Check([string]$name, [bool]$ok, [string]$detail) {
    if ($ok) { Write-Host "ok: $name ($detail)" } else { Write-Host "FAIL: $name ($detail)"; $script:failed = $true }
}

# "table number" -> name, as dumpstringtables prints them after an echo. a host
# prints the server's tables, then its own client's; a guest only the latter.
# the first of each name is the one wanted.
function Read-Tables([string[]]$lines, [string]$echo) {
    $entries = @{}
    $seen = @{}
    $inside = $false
    $table = ''
    foreach ($line in $lines) {
        if ($line -match '^\s*p2sr_\w+') { $inside = $line.Trim() -eq $echo; continue }
        if (-not $inside) { continue }
        if ($line -match '^Table (\S+)') {
            $table = if ($seen[$Matches[1]]) { '' } else { $Matches[1] }
            $seen[$Matches[1]] = $true
        } elseif ($table -and $line -match '^(?:d\(\d+\))?\s+(\d+) : (.*)$') {
            $entries["$table $($Matches[1])"] = $Matches[2].Trim()
        }
    }
    $entries
}

function Read-Entities([string[]]$lines) {
    $inside = $false
    foreach ($line in $lines) {
        if ($line -match '^\s*p2sr_\w+') { $inside = $line.Trim() -eq 'p2sr_entities'; continue }
        # a player's view model is only sent to that player.
        if ($inside -and $line -notmatch 'ViewModel' -and $line -match '^Ent\s+(\d+):\s*(.*)$') {
            "$($Matches[1]) $($Matches[2].Trim())"
        }
    }
}

$loads = @($hostLines | Where-Object { $_ -match 'savestate [12] loaded' }).Count
$refused = @($hostLines | Where-Object { $_ -match "savestate [12] couldn't|savestate: " })
Test-Check 'every load worked, and no entry got another number' (
    $loads -eq 15 -and $refused.Count -eq 0
) "$loads of 15; $($refused -join '; ')"

$before = Read-Tables $hostLines 'p2sr_tables before'
$server = Read-Tables $hostLines 'p2sr_tables after'
$guest = Read-Tables $guestLines 'p2sr_tables after'
Test-Check 'the loads had new entries to keep' (
    $server.Count -gt $before.Count + 20
) "$($before.Count) entries before the save, $($server.Count) at the end"
$other = @($server.Keys | Where-Object { $guest[$_] -cne $server[$_] } | Sort-Object)
$detail = (
    $other | Select-Object -First 5 | ForEach-Object { "$_ is $($server[$_]) on the host, $($guest[$_]) on the guest" }
) -join '; '
Test-Check 'every number means the same on the guest' (
    $server.Count -gt 0 -and $other.Count -eq 0
) "$($server.Count) entries; $detail"

$hostEntities = @(Read-Entities $hostLines)
$guestEntities = @(Read-Entities $guestLines)
$apart = @(Compare-Object $hostEntities $guestEntities)
Test-Check 'both games have the same entities' (
    $hostEntities.Count -gt 0 -and $apart.Count -eq 0
) "$($hostEntities.Count) entities, $($apart.Count) apart"
$lost = @($guestLines | Where-Object { $_ -match 'Disconnect|timed out|Connection to server|FindStringIndex' })
Test-Check 'the guest stayed connected' ($lost.Count -eq 0) ($lost -join '; ')

if ($failed) { Write-Host "FAIL (user data kept in $($folders.host) and $($folders.guest))"; exit 1 }
foreach ($folder in $folders.Values) { Remove-Item -LiteralPath $folder -Recurse -Force -ErrorAction Continue }
Write-Host 'PASS'
