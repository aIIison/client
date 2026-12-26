# The connection log belongs to this start of Steam. No real processes or Steam files are touched.
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'lib/game_process.ps1')
$log = [IO.Path]::GetTempFileName()
try {
    $start = [datetime]'2026-12-18T11:49:49'
    if (Test-SteamConnection $log $start) { throw 'accepted an empty log' }
    if (Test-SteamConnection "$log.missing" $start) { throw 'accepted a missing log' }
    $online = '[2026-12-18 11:50:21] [Logged On, 4, 7] [U:1:42] connected'
    Set-Content -LiteralPath $log -Value $online
    if (-not (Test-SteamConnection $log $start)) { throw 'missed a sign-in' }
    if (Test-SteamConnection $log $start.AddMinutes(1)) { throw 'accepted an older session' }
    foreach ($state in 'Logging On', 'Logged Off', 'Disconnected') {
        Add-Content -LiteralPath $log -Value ($online.Replace('Logged On', $state))
        if (Test-SteamConnection $log $start) { throw "accepted $state" }
    }
    Set-Content -LiteralPath $log -Value ($online.Replace('1:42', '1:0'))
    if (Test-SteamConnection $log $start) { throw 'accepted an anonymous account' }

    # A launcher appears long enough to pass the first check, then exits during the settling delay.
    function Get-Process { return $true }
    function Test-LinuxSteamReady { $script:checks += 1; return $script:checks -eq 2 }
    function Start-Sleep { }
    $script:checks = 0
    $onWindows = $false
    try {
        Wait-SteamReady 1
        throw 'accepted a launcher that exited'
    } catch {
        if ($_.Exception.Message -notlike 'Steam exited*') { throw }
    }
} finally {
    Remove-Item -LiteralPath $log
}
