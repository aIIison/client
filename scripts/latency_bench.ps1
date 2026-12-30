#!/usr/bin/env pwsh
# Latency and frame pacing: a short game run of a fixed scene, in front. See
# docs/benchmarking.md, "Latency and frame pacing".
#
#   pwsh scripts/latency_bench.ps1
#   pwsh scripts/latency_bench.ps1 -FpsMax 0 -Mode borderless -Seconds 20
#   pwsh scripts/latency_bench.ps1 -LatencyMode reflex -DriverTimings   (Video > NVIDIA Reflex On, #1177, #1180; NVIDIA's own timings)
#   pwsh scripts/latency_bench.ps1 -DxvkConfig 'd3d9.maxFrameLatency = 1'   (a DXVK option for the run, #1176)
param(
    [string]$Build = '',
    [string]$Game = '',
    # the display modes, each traced in turn. The test copy can't change the
    # screen's mode (scripts/lib/game_launcher.cs), but the game and DXVK
    # still make a fullscreen swapchain.
    [ValidateSet('windowed', 'borderless', 'fullscreen')][string[]]$Mode = @('windowed', 'borderless', 'fullscreen'),
    # fps_max for the run; 0 is uncapped. #1158 measures at the 999 cap.
    [ValidateRange(0, 10000)][int]$FpsMax = 999,
    # mat_vsync for the run: fullscreen through DXVK (FIFO with 1, IMMEDIATE
    # with 0), windowed and borderless through the client's Vulkan layer (#1175).
    [ValidateRange(0, 1)][int]$Vsync = 0,
    [ValidateRange(3, 120)][int]$Seconds = 10,
    [ValidateRange(1, 60)][int]$SettleSeconds = 3,
    [ValidateRange(0, 120)][int]$WarmupSeconds = 5,
    [string]$Map = 'sp_a1_intro3',
    [string]$OutputDirectory = '',
    # console commands run before the warmup, e.g. 'p2sr_pacing_test 5'
    # to measure the client's pacing where Reflex or Anti-Lag 2 is there.
    [string[]]$Commands = @(),
    # the Video page's NVIDIA Reflex and AMD Anti-Lag 2 rows for the run
    # (#1177, #1180): client (both Off), reflex, boost (On + Boost) or
    # anti_lag; empty keeps the default.
    [ValidateSet('', 'client', 'reflex', 'boost', 'anti_lag')][string]$LatencyMode = '',
    # collect NVIDIA's own times of each frame (p2sr_latency_timings), which
    # sets Reflex's markers while it collects; off, nothing extra runs.
    [switch]$DriverTimings,
    # DXVK_CONFIG for the run's game, e.g. 'd3d9.maxFrameLatency = 1' (#1176);
    # it takes the place of any the client sets.
    [string]$DxvkConfig = '',
    # start the game without the client's Vulkan layer (P2SR_NO_VULKAN_LAYER),
    # to measure what the layer costs: no input to display then.
    [switch]$NoLayer
)

# What a run keeps:
# Latency and frame pacing (#1161): a short game run of a fixed scene.
# For each display mode it traces the frames (p2sr_trace) and keeps
# the client's trace summary (average fps, 1% and 0.1% lows, frame time
# standard deviation, input to present, input to display where the driver
# says when it showed a frame (#1176), mouse messages per frame) and the
# present path DXVK chose (present mode, swapchain images). Writes
# summary.md, the frame logs and the runs' logs to the output folder. The
# game runs through scripts/game_test.ps1, muted and in front (hidden on
# Linux). See docs/benchmarking.md, "Latency and frame pacing".

$ErrorActionPreference = 'Stop'
$onWindows = ($PSVersionTable.PSEdition -eq 'Desktop') -or $IsWindows
$repo = Split-Path -Parent $PSScriptRoot
. (Join-Path $PSScriptRoot 'lib/build_folder.ps1')

if (-not $OutputDirectory) {
    $OutputDirectory = Join-Path $repo ('artifacts/latency/' + (Get-Date -Format 'yyyyMMdd-HHmmss'))
}

# a relative output folder is under the repository.
if (-not [IO.Path]::IsPathRooted($OutputDirectory)) {
    $OutputDirectory = Join-Path $repo $OutputDirectory
}

$output = [IO.Path]::GetFullPath($OutputDirectory)
New-Item -ItemType Directory -Force -Path $output | Out-Null

# borderless and fullscreen cover the screen, as they do for a player. The test
# copy can't change the screen's mode, so a smaller fullscreen size would still
# present into a screen-sized swapchain, scaled every frame, and measure that
# scaling instead of fullscreen (#1167). The window gets a size of its own, so
# its swapchain is told apart from borderless's in DXVK's log, which has no
# times; fullscreen's is the one after a reset that asked for a fullscreen one.
# On Linux the game runs under gamescope's own 1280x720 output.
# the window modes' sizes; the screen's own where Windows says.
$screen = @{ Width = 1280; Height = 720 }
if ($onWindows) {
    # not Win32_VideoController's: that can still be the size of a screen that is gone, and fullscreen at a size the
    # screen doesn't have comes out as 640x480.
    Add-Type -Name Screen -Namespace P2sr -MemberDefinition @'
[DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
[DllImport("user32.dll")] public static extern int GetSystemMetrics(int index);
'@
    [void][P2sr.Screen]::SetProcessDPIAware()
    $screen = @{ Width = [P2sr.Screen]::GetSystemMetrics(0); Height = [P2sr.Screen]::GetSystemMetrics(1) }
}

$modes = @{
    windowed   = @{ Width = 1024; Height = 576; Windowed = 1; NoBorder = 0 }
    borderless = @{ Width = $screen.Width; Height = $screen.Height; Windowed = 1; NoBorder = 1 }
    fullscreen = @{ Width = $screen.Width; Height = $screen.Height; Windowed = 0; NoBorder = 0 }
}

# what the client's log lines look like.
$displayPattern = 'input to display \((\d+) frames\) p50 ([\d.]+) p90 ([\d.]+) p99 ([\d.]+) max ([\d.]+) ms'
$summaryPattern = 'trace summary: frames (\d+), average ([\d.]+) fps, 1% low ([\d.]+) fps, 0\.1% low ([\d.]+) fps, frame time sd ([\d.]+) ms; input to present \((\d+) frames\) p50 ([\d.]+) p90 ([\d.]+) p99 ([\d.]+) max ([\d.]+) ms; mouse messages per frame \((\d+) frames\) average ([\d.]+) max (\d+)'

# what is read out of each run, by mode.
$results = @{}
$swapchains = @{}
$presentPaths = @{}
$lowLatency = @{}
$timingLines = @{}
$runs = [Collections.Generic.List[string]]::new()
$script:dxvkVersion = ''
$script:dxvkDevice = ''

# one game run of the given modes, its user data in <output>/<name>: the
# trace summaries and swapchains it left go into $results and $swapchains.
# -LatencyMode as the Video page's rows (#1180): client is both Off.
$latencyRows = @{
    client   = "video_reflex = off`nvideo_anti_lag = off`n"
    reflex   = "video_reflex = on`n"
    boost    = "video_reflex = boost`n"
    anti_lag = "video_anti_lag = on`n"
}

function Invoke-Run([string]$Name, [string[]]$RunModes) {
    $data = Join-Path $output $Name
    New-Item -ItemType Directory -Force -Path $data | Out-Null

    # the run's settings: the client applies fps_max from its config too.
    $latencyRow = if ($LatencyMode) { $latencyRows[$LatencyMode] }
    $config = "version = 2`ngame_options.fps_max = $FpsMax`n$latencyRow"
    [IO.File]::WriteAllText((Join-Path $data 'config.ini'), $config)

    # the run's test script: set up, then trace each mode in turn.
    $lines = [Collections.Generic.List[string]]::new()
    $lines.Add('// written by scripts/latency_bench.ps1 (#1161); a fixed scene, no input.')
    $lines.Add('p2sr_wait 30')
    $lines.Add("map $Map")
    $lines.Add('p2sr_wait_event map_loaded 120')
    $lines.Add('p2sr_wait_event level_start 60')
    $lines.Add("fps_max $FpsMax")
    $lines.Add("mat_vsync $Vsync")
    foreach ($command in $Commands) { $lines.Add($command) }
    if ($WarmupSeconds) { $lines.Add("p2sr_wait_seconds $WarmupSeconds") }

    foreach ($modeName in $RunModes) {
        $video = $modes[$modeName]
        $lines.Add("mat_setvideomode $($video.Width) $($video.Height) $($video.Windowed) $($video.NoBorder)")

        # again: the client puts the cap back a moment after a load.
        $lines.Add("fps_max $FpsMax")
        $lines.Add("p2sr_wait_seconds $SettleSeconds")
        $lines.Add("echo p2sr_latency_mode $modeName")
        $lines.Add('p2sr_trace 1')
        if ($DriverTimings) { $lines.Add('p2sr_latency_timings 1') }
        $lines.Add("p2sr_wait_seconds $Seconds")
        $lines.Add('p2sr_trace 0')
        $lines.Add('p2sr_status')
        if ($DriverTimings) {
            $lines.Add('p2sr_latency_timings')
            $lines.Add('p2sr_latency_timings 0')
        }
    }
    $lines.Add('p2sr_pass')
    $scriptPath = Join-Path $output "$Name.cfg"
    [IO.File]::WriteAllText($scriptPath, ($lines -join "`n") + "`n")

    # a warm-up, then each mode's settle and capture, with room to spare.
    $timeout = 120 + $WarmupSeconds + $RunModes.Count * ($Seconds + $SettleSeconds + 10)
    $arguments = @{
        Script         = $scriptPath
        DataFolder     = $data
        FullSpeed      = $true
        TimeoutSeconds = $timeout
    }
    if (-not $onWindows) { $arguments.GamescopeDisplay = $screen }
    if ($Build) { $arguments.Build = $Build }
    if ($Game) { $arguments.Game = $Game }

    # the game inherits this process's environment (scripts/lib/game_launcher.cs).
    # run it, with the DXVK switches set only while it runs.
    $savedConfig = $env:DXVK_CONFIG
    $savedLayer = $env:P2SR_NO_VULKAN_LAYER
    if ($DxvkConfig) { $env:DXVK_CONFIG = $DxvkConfig }
    if ($NoLayer) { $env:P2SR_NO_VULKAN_LAYER = '1' }
    try {
        & (Join-Path $PSScriptRoot 'game_test.ps1') @arguments | Out-Host
    } finally {
        $env:DXVK_CONFIG = $savedConfig
        $env:P2SR_NO_VULKAN_LAYER = $savedLayer
    }
    $runs.Add("$Name run: $(if ($LASTEXITCODE -eq 0) { 'passed' } else { 'failed' }), logs in ``$Name/logs``")
    $trace = Join-Path $data 'logs/frame_metrics.csv'
    if (Test-Path -LiteralPath $trace) { Copy-Item -LiteralPath $trace -Destination (Join-Path $output "frame_metrics-$Name.csv") }

    # read the console: each mode's marker, then what the client said about it.
    $console = Join-Path $data 'logs/console.log'
    $current = ''
    $last = ''
    foreach ($line in @(if (Test-Path -LiteralPath $console) { Get-Content -LiteralPath $console })) {
        $marker = [regex]::Match($line, '^p2sr_latency_mode (\w+)\s*$')
        if ($marker.Success) {
            $last = ''
            $current = $marker.Groups[1].Value
            continue
        }
        $asked = [regex]::Match($line, '\[p2sr\]\s+present: (.+?)\s*$')
        if ($asked.Success -and $last) {
            $presentPaths[$last] = $asked.Groups[1].Value
            continue
        }

        # the path Low latency took (#1177), on the line after present:.
        $path = [regex]::Match($line, '\[p2sr\]\s+low latency: (.+?)\s*$')
        if ($path.Success -and $last) {
            $lowLatency[$last] = $path.Groups[1].Value
            continue
        }

        # NVIDIA's own times of the mode's frames (#1177), after p2sr_status.
        $timed = [regex]::Match($line, '\[p2sr\] latency timings: (.+?)\s*$')
        if ($timed.Success -and $last) {
            $timingLines[$last] = $timed.Groups[1].Value
            $last = ''
            continue
        }

        # the trace summary closes a mode.
        $match = [regex]::Match($line, $summaryPattern)
        if ($match.Success -and $current) {
            $values = @($match.Groups | Select-Object -Skip 1 | ForEach-Object { [double]$_.Value })
            $results[$current] = [pscustomobject]@{
                Frames        = [int]$values[0]
                AverageFps    = $values[1]
                Low1Fps       = $values[2]
                Low01Fps      = $values[3]
                FrameSdMs     = $values[4]
                LatencyFrames = [int]$values[5]
                LatencyP50Ms  = $values[6]
                LatencyP90Ms  = $values[7]
                LatencyP99Ms  = $values[8]
                LatencyMaxMs  = $values[9]
                MouseFrames   = [int]$values[10]
                MouseAverage  = $values[11]
                MouseMax      = [int]$values[12]
                DisplayFrames = 0
            }
            $display = [regex]::Match($line, $displayPattern)
            if ($display.Success) {
                $shown = @($display.Groups | Select-Object -Skip 1 | ForEach-Object { [double]$_.Value })
                $members = @{
                    DisplayFrames = [int]$shown[0]
                    DisplayP50Ms  = $shown[1]
                    DisplayP90Ms  = $shown[2]
                    DisplayP99Ms  = $shown[3]
                    DisplayMaxMs  = $shown[4]
                }
                $results[$current] | Add-Member -NotePropertyMembers $members -Force
            }
            $last = $current
            $current = ''
        }
    }

    # DXVK's swapchains ("Presenter: Actual swapchain properties:" and the
    # lines under it) in the order DXVK made them. A windowed mode's is the
    # last one of its size in its run. Fullscreen's takes the screen's size
    # (the test copy keeps the desktop's mode), so its is the last one made
    # after a reset that asked for "Windowed: false", or the borderless one
    # it kept.
    # each swapchain DXVK logged, to say how each mode presented.
    $dxvkLog = Get-ChildItem -LiteralPath (Join-Path $data 'logs') -Filter '*d3d9*.log' -ErrorAction SilentlyContinue | Select-Object -First 1
    $blocks = [Collections.Generic.List[object]]::new()
    $block = $null
    $windowed = $true
    foreach ($line in @(if ($dxvkLog) { Get-Content -LiteralPath $dxvkLog.FullName })) {
        if (-not $script:dxvkVersion -and $line -match 'DXVK:\s*(v\S+)') { $script:dxvkVersion = $Matches[1] }
        if (-not $script:dxvkDevice -and $line -match 'Device name\s*:?\s*:\s*(.+?)\s*$') { $script:dxvkDevice = $Matches[1] }
        if ($line -match '- Windowed:\s*(true|false)') { $windowed = $Matches[1] -eq 'true' }
        if ($line -match 'Actual swap ?chain properties') {
            $block = [pscustomobject]@{ PresentMode = ''; Size = ''; Images = ''; Windowed = $windowed }
            $blocks.Add($block)
        } elseif ($block -and $line -match 'Present mode:\s*(.+?)\s*$') {
            $block.PresentMode = $Matches[1]
        } elseif ($block -and $line -match 'Buffer size:\s*(\d+x\d+)') {
            $block.Size = $Matches[1]
        } elseif ($block -and $line -match 'Image count:\s*(\d+)') {
            $block.Images = $Matches[1]
        } elseif ($line -notmatch '^\s*(info|warn|err):\s{2,}') {
            $block = $null
        }
    }

    # a mode's own swapchain is told apart by windowed and size.
    foreach ($modeName in $RunModes) {
        $size = "$($modes[$modeName].Width)x$($modes[$modeName].Height)"

        if ($modeName -eq 'fullscreen') {
            $own = @($blocks | Where-Object { -not $_.Windowed })
        } else {
            $own = @($blocks | Where-Object { $_.Windowed -and $_.Size -eq $size })
        }

        # a reset to the size the swapchain already has keeps it: the last one of that size.
        if (-not $own) { $own = @($blocks | Where-Object { $_.Size -eq $size }) }
        $swapchains[$modeName] = @($own) | Select-Object -Last 1
    }
}

# check the mode the render hook saw, even when a reset left the previous swapchain in place.
function Test-VideoMode([string]$Name) {
    $video = $modes[$Name]
    $size = "$($video.Width)x$($video.Height)"
    $kind = @{ windowed = 'window'; borderless = 'borderless window'; fullscreen = 'fullscreen' }
    $expected = "$($kind[$Name]) $size"
    $actual = $presentPaths[$Name]

    if (-not $actual) { return "expected $expected, no present line in p2sr_status" }
    if ($actual -notmatch "^$expected\b") { return "expected $expected, got $actual" }

    $swapchain = $swapchains[$Name]
    if ($swapchain.Size -and $swapchain.Size -ne $size) {
        return "expected $expected, DXVK reported $($swapchain.Size)"
    }
}

Invoke-Run 'run' $Mode

# write the summary.
$text = [Text.StringBuilder]::new()
$os = if ($onWindows) { 'Windows' } else { 'Linux' }

# where the game showed.
$shown = 'in front'

if (-not $onWindows) {
    $shown = 'hidden under xvfb-run'
    if (Get-Command gamescope -ErrorAction SilentlyContinue) { $shown = 'hidden under gamescope''s headless backend' }
}

# the core that ran, told apart by the start of its hash.
$builtTo = if ($Build) { $Build } else { Get-BuildFolder }

$coreName = if ($onWindows) { 'p2sr_core.dll' } else { 'p2sr_core.so' }
$core = Join-Path $builtTo $coreName
$hash = '?'

if (Test-Path -LiteralPath $core) {
    $hash = (Get-FileHash -LiteralPath $core -Algorithm SHA256).Hash.Substring(0, 12)
}

[void]$text.AppendLine("# Latency bench $(Split-Path -Leaf $output)")
[void]$text.AppendLine()

# the line under the heading: what was run, and on what.
$settings = "Map ``$Map``, fps_max $FpsMax, mat_vsync $Vsync,"
if ($LatencyMode) { $settings += " latency mode $LatencyMode (Video rows)," }
if ($DxvkConfig) { $settings += " DXVK_CONFIG ``$DxvkConfig``," }
if ($NoLayer) { $settings += ' without the client''s Vulkan layer,' }
if ($Commands) { $settings += ' commands ``' + ($Commands -join '; ') + '``,' }
$dxvk = if ($script:dxvkVersion) { $script:dxvkVersion } else { 'unknown' }
if ($script:dxvkDevice) { $dxvk += " on $script:dxvkDevice" }
[void]$text.AppendLine("$settings $Seconds s per mode, $os, $shown, requested screen size $($screen.Width)x$($screen.Height), core ``$hash``, DXVK $dxvk.")
[void]$text.AppendLine()
[void]$text.AppendLine('| Mode | Frames | Avg FPS | 1% low | 0.1% low | Frame time SD ms | Input to present p50 / p90 / p99 / max ms | Input to display p50 / p90 / p99 / max ms | Mouse msgs per frame avg / max | Present mode | Images |')
[void]$text.AppendLine('|---|---:|---:|---:|---:|---:|---|---|---|---|---:|')
$failures = [Collections.Generic.List[string]]::new()

# one table row per mode.
foreach ($name in $Mode) {
    $result = $results[$name]
    $swapchain = $swapchains[$name]
    $present = if ($swapchain) { $swapchain.PresentMode } else { 'not in the DXVK log' }
    $images = if ($swapchain) { $swapchain.Images } else { '-' }
    if (-not $result) {
        $failures.Add("${name}: no trace summary")
        [void]$text.AppendLine("| $name | no trace summary | | | | | | | | $present | $images |")
        continue
    }

    if (-not $onWindows) {
        $problem = Test-VideoMode $name
        if ($problem) {
            $failures.Add("${name}: $problem")
            [void]$text.AppendLine("| $name | invalid mode | | | | | | | | | |")
            continue
        }
    }

    $percentiles = '{0:N3} / {1:N3} / {2:N3} / {3:N3} ({4} frames)'
    $latency = 'no paired frames'

    if ($result.LatencyFrames) {
        $latency = $percentiles -f $result.LatencyP50Ms, $result.LatencyP90Ms, $result.LatencyP99Ms,
            $result.LatencyMaxMs, $result.LatencyFrames
    }

    $display = 'not timed'

    if ($result.DisplayFrames) {
        $display = $percentiles -f $result.DisplayP50Ms, $result.DisplayP90Ms, $result.DisplayP99Ms,
            $result.DisplayMaxMs, $result.DisplayFrames
    }

    $mouse = if ($result.MouseFrames) { '{0:N2} / {1}' -f $result.MouseAverage, $result.MouseMax } else { 'not counted' }
    [void]$text.AppendLine(('| {0} | {1} | {2:N1} | {3:N1} | {4:N1} | {5:N3} | {6} | {7} | {8} | {9} | {10} |' -f
        $name, $result.Frames, $result.AverageFps, $result.Low1Fps, $result.Low01Fps, $result.FrameSdMs, $latency, $display, $mouse, $present, $images))
}

[void]$text.AppendLine()

# what the columns measure, and what this system can't say.
$caveat = 'Mouse messages aren''t counted on Linux (SDL takes the mouse, no window message per report); bench.ps1 times the frames from outside'

if ($onWindows) {
    $caveat = 'Nobody moves the mouse here, so mouse messages are near 0; whether a mode presents by independent flip or is composed needs PresentMon'
}

[void]$text.AppendLine("Input to present runs from the frame's last input read (IInputSystem::PollInputState) to its Present returning from DXVK; input to display to the driver saying it showed that present (vkWaitForPresentKHR in the client's Vulkan layer). $caveat (docs/benchmarking.md).")
foreach ($name in $Mode) {
    if (-not $presentPaths[$name]) { continue }

    $low = if ($lowLatency[$name]) { $lowLatency[$name] } else { 'not reported' }
    [void]$text.AppendLine("- $name, as p2sr_status saw it: $($presentPaths[$name]); low latency: $low")
}

foreach ($name in $Mode) {
    if (-not $timingLines[$name]) { continue }

    [void]$text.AppendLine("- $name, driver timings (vkGetLatencyTimingsNV): $($timingLines[$name])")
}

foreach ($failure in $failures) { [void]$text.AppendLine("- FAIL: $failure") }
foreach ($run in $runs) { [void]$text.AppendLine("- $run") }
$text.ToString() | Set-Content -LiteralPath (Join-Path $output 'summary.md')
Write-Host
Write-Host $text.ToString()
Write-Host "Results: $output"
if ($failures.Count) { exit 1 }

exit 0
