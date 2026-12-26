# How many ticks the game runs in one frame on this machine: a slow one runs several, and what a frame decides
# comes up to that much later. Dot-source it: . (Join-Path $repo 'scripts/lib/frame_ticks.ps1')
# Works in Windows PowerShell 5.1 and PowerShell 7.

# for a test's script: 30 frames with their ticks in the log.
$frameTicksLines = 'p2sr_debug_events 2', 'p2sr_wait 30'

# from the log of p2sr_debug_events 2, one at least: nine frames in ten run no more.
function Get-FrameTicks([string[]]$Log) {
    $ticks = @($Log | ForEach-Object { if ($_ -match 'event frame .* tick=(\d+) ') { [int]$Matches[1] } })
    $steps = @(for ($index = 1; $index -lt $ticks.Count; ++$index) { $ticks[$index] - $ticks[$index - 1] })

    # the step over a load, or between two logged stretches, isn't a frame.
    $steps = @($steps | Where-Object { $_ -ge 0 -and $_ -le 30 } | Sort-Object)
    if ($steps.Count -eq 0) { return 1 }
    return [math]::Max(1, $steps[[int][math]::Floor($steps.Count * 0.9)])
}
