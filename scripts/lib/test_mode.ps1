# Whether a core library has the in-game test mode (tests/in_game/, docs/testing.md), which no player's has. Dot-source
# it: . (Join-Path $PSScriptRoot 'lib/test_mode.ps1')
# Works in Windows PowerShell 5.1 and PowerShell 7.

# it has the name of a command that only tests/in_game/ adds.
function Test-InGameTests([string]$Core) {
    return [bool](Select-String -LiteralPath $Core -SimpleMatch 'p2sr_test_teleport' -Quiet)
}
