#!/usr/bin/env pwsh
# Solo Co-op on Doors, with a recorded partner. The two messages must reach
# the client's feed once each. Finishing chat.cfg alone doesn't show that.
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/test_checks.ps1')

$data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-chat-' + [guid]::NewGuid().ToString('N'))
$arguments = @{ Script = (Join-Path $PSScriptRoot 'chat.cfg'); DataFolder = $data }
if ($Build) { $arguments.Build = $Build }
if ($Game) { $arguments.Game = $Game }
try {
    & (Join-Path $repo 'scripts/game_test.ps1') @arguments
    if ($LASTEXITCODE -ne 0) { exit 1 }
    $console = Join-Path $data 'logs/console.log'
    $lines = @(Get-Content -LiteralPath $console -Encoding UTF8 | ForEach-Object { $_.TrimEnd() })
} finally {
    Remove-Item -LiteralPath $data -Recurse -Force -ErrorAction SilentlyContinue
}

# Each p2sr_chat prints the newest three messages again. Only count the
# report right after submit, before disconnect changes the partner's name.
$failed = $false
$report = Get-Between $lines 'chat after submit' 'chat before disconnect'
$messages = @($report -split "`n" | Where-Object { $_ -match '^\[p2sr\] chat line: player 1: ' })
Test-Check 'the typed and pasted messages reached the feed once each, in order' (
    $messages.Count -eq 2 -and $messages[0] -match ': hello$' -and $messages[1] -match ': hello world, pasted$'
) "found $($messages.Count) messages from player 1"
Test-Check 'the box sent the pasted line and closed' (
    $report.Contains('chat sent: say "hello world, pasted"') -and $report.Contains('chat: box closed, takeover hooked')
) 'missing send or closed box'
Test-Check 'the client kept the rename out of chat' (
    $report.Contains('chat kept out (client rename)') -and $report -notmatch 'chat line: .*changed name to'
) 'rename missing or shown'
Test-Check 'the game did not also print a copy' (
    $report.Contains(' 0 to the game''s feed')
) 'the line reached the game too'
Test-Check 'select all, cut and paste changed the box' (
    $lines -contains '[p2sr] chat input: [hello world]' -and
    $lines -contains '[p2sr] chat clipboard: hello world' -and
    $lines -contains '[p2sr] chat input: hello world, pasted'
) 'missing selection, clipboard or pasted text'

if ($failed) { exit 1 }
Write-Host 'PASS'
