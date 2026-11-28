param(
    [Parameter(Mandatory)][string[]]$Command,
    [Parameter(Mandatory)][string]$Password,
    [int]$Port = 2121,
    [ValidateRange(1, 600)][int]$TimeoutSeconds = 30
)

# Sends console commands to a Portal 2 started with -netconport/-netconpassword
# (for example by scripts/bench.ps1 -KeepGameOpen) and prints the console
# output they produce. A trailing echo marks the end of that output.
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'netcon.ps1')

Connect-Netcon -Port $Port -Password $Password -TimeoutSeconds $TimeoutSeconds
try {
    Invoke-Game $Command $TimeoutSeconds
} finally {
    Disconnect-Netcon
}
