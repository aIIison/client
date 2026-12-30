param(
    # Each variant is "name=command;command" or "name@target=command;command".
    # The target is "client" (the default: the game started through our boot
    # binary from -ClientDirectory), "baseline" (the same from
    # -BaselineClientDirectory, e.g. a build of main) or "stock" (portal2.exe /
    # portal2.sh started directly with the same arguments). Commands run before every capture of that variant, so a
    # variant must fully describe its state (for example both "x 0" and "x 1"
    # variants, not only the change). The first variant is the baseline.
    [string[]]$Variant = @('client='),
    # A named set of variants; replaces -Variant. "overhead": the client with
    # all of its UI hidden and no demo recorded against the stock game, to
    # police the per-frame budget (plan section 3.1). "change": -BaselineClientDirectory ("before")
    # against -ClientDirectory ("after"), for performance PRs. "loads": times
    # loads (-LoadScenario) instead of frames, for the -Variant list given, by
    # default every performance fix off against on (p2sr_performance 0|1).
    [ValidateSet('', 'overhead', 'change', 'loads')][string]$Preset = '',
    # What -Preset loads times, each once per variant and round: "cm" a
    # challenge mode restart_level, "elevator" the changelevel an elevator
    # runs, "save" loading a save, "coop" a split-screen coop changelevel.
    # In the order given; challenge mode goes last by default (#158, #193).
    [ValidateSet('cm', 'elevator', 'save', 'coop')][string[]]$LoadScenario = @('elevator', 'save', 'coop', 'cm'),
    [ValidateRange(1, 50)][int]$Rounds = 5,
    [ValidateRange(3, 120)][int]$Seconds = 10,
    [ValidateRange(0, 60)][double]$SettleSeconds = 2,
    [ValidateRange(0, 120)][int]$WarmupSeconds = 10,
    [string]$Map = 'mp_coop_lobby_3',
    [switch]$SinglePlayer,
    [int]$FpsMax = 0,
    # Where frame times come from. "counter" (Windows) reads the engine's own
    # frame count from outside the game (lib/frame_times.py) and sees every
    # target. So does "mesa" (Linux), the overlay layer that comes with Mesa's
    # Vulkan drivers, and "presentmon" (Windows), which times presents and has
    # the CPU's and GPU's share, but with some drivers sees none of a game on a
    # desktop of its own. "client" reads the client's own frame log (p2sr_trace,
    # logs/frame_metrics.csv in its user data), which only client targets have.
    # "auto" is counter on Windows and mesa on Linux.
    [ValidateSet('auto', 'counter', 'presentmon', 'mesa', 'client')][string]$Capture = 'auto',
    # PresentMon's console build; else $env:PRESENTMON, PresentMon on PATH,
    # or .tools/PresentMon.exe in this repository (docs/benchmarking.md).
    [string]$PresentMon = '',
    # The folder with p2sr(.exe) and p2sr_core; defaults to the Release build.
    [string]$ClientDirectory = '',
    # Another client build for the "baseline" target.
    [string]$BaselineClientDirectory = '',
    # The Portal 2 folder; found through Steam when empty. Nothing in it is
    # ever written.
    [string]$GameRoot = '',
    [string]$OutputDirectory = '',
    [int]$NetconPort = 2121,
    [string]$NetconPassword = '',
    [string[]]$LaunchOption = @('-vulkan'),
    # How long to wait for a Portal 2 someone else started to close.
    [ValidateRange(0, 86400)][int]$WaitForGameSeconds = 1800,
    # Leave server plugins that the user's configs load (plugin_load in
    # autoexec.cfg) running instead of unloading them before measuring.
    [switch]$KeepPlugins,
    # How long loaded plugins get to settle before they are unloaded (#79):
    # SAR checks its board API key on a thread of its own when it loads, and
    # unloading it while that runs crashes the game inside SAR.
    [ValidateRange(0, 600)][int]$PluginSettleSeconds = 20,
    [switch]$KeepGameOpen
)

$ErrorActionPreference = 'Stop'

$repo = Split-Path -Parent $PSScriptRoot
. (Join-Path $PSScriptRoot 'lib/game_process.ps1')
. (Join-Path $PSScriptRoot 'lib/netcon.ps1')

if ($Preset -eq 'overhead') {
    # in a map only the HUD shows by itself. a demo makes every frame with a game tick longer, in the stock game too,
    # and only the client records one by itself.
    $Variant = @('stock@stock=', 'client@client=p2sr_feature hud 0;p2sr_feature auto_demos 0;stop')
} elseif ($Preset -eq 'change') {
    $Variant = @('before@baseline=', 'after@client=')
} elseif ($Preset -eq 'loads' -and -not $PSBoundParameters.ContainsKey('Variant')) {
    $Variant = @('off=p2sr_performance 0', 'on=p2sr_performance 1')
}
$timeLoads = $Preset -eq 'loads'

if (-not $GameRoot) {
    $GameRoot = Find-GameRoot
}
$GameRoot = [IO.Path]::GetFullPath($GameRoot)
if (-not $ClientDirectory) { $ClientDirectory = Get-BuildFolder }
# the client folder each target starts from; stock has none.
$clientFolders = @{ client = [IO.Path]::GetFullPath($ClientDirectory) }
if ($BaselineClientDirectory) {
    $clientFolders['baseline'] = [IO.Path]::GetFullPath($BaselineClientDirectory)
}
function Get-BootPath([string]$Target) {
    Join-Path $clientFolders[$Target] $(if ($onWindows) { 'p2sr.exe' } else { 'p2sr' })
}
function Get-CorePath([string]$Target) {
    Join-Path $clientFolders[$Target] $(if ($onWindows) { 'p2sr_core.dll' } else { 'p2sr_core.so' })
}

# where the results go: never inside the game.
if (-not $OutputDirectory) {
    $OutputDirectory = Join-Path $repo ('artifacts/bench/' + (Get-Date -Format 'yyyyMMdd-HHmmss'))
}
$output = if ([IO.Path]::IsPathRooted($OutputDirectory)) {
    [IO.Path]::GetFullPath($OutputDirectory)
} else {
    [IO.Path]::GetFullPath((Join-Path $repo $OutputDirectory))
}
if ($output.StartsWith($GameRoot, [StringComparison]::OrdinalIgnoreCase)) {
    throw "$output is inside the Portal 2 install; write the results somewhere else."
}
New-Item -ItemType Directory -Force $output | Out-Null
# the client keeps its config, history and logs for this run here, so a
# benchmark never touches the user's own data and loads none of their mods.
$userData = Join-Path $output 'user-data'
Initialize-TestConfig -UserData $userData

# read each "name@target=command;command" into a variant.
$variants = @(foreach ($spec in $Variant) {
    # cut it at the "=" and the "@".
    $separator = $spec.IndexOf('=')
    if ($separator -lt 1) {
        throw "Variant '$spec' must be name=command;command or name@target=command;command"
    }
    $name = $spec.Substring(0, $separator)
    $target = 'client'
    $at = $name.IndexOf('@')
    if ($at -ge 0) {
        $target = $name.Substring($at + 1)
        $name = $name.Substring(0, $at)
    }

    # check the target and the name.
    if ($target -notin 'client', 'baseline', 'stock') {
        throw "Variant '$spec' has target '$target'; use client, baseline or stock."
    }
    if ($target -eq 'baseline' -and -not $BaselineClientDirectory) {
        throw "Variant '$spec' runs the baseline client; pass -BaselineClientDirectory."
    }
    if (-not $name) {
        throw "Variant '$spec' has no name."
    }

    [pscustomobject]@{
        Name     = $name
        Target   = $target
        Commands = @($spec.Substring($separator + 1).Split(';') | ForEach-Object { $_.Trim() } | Where-Object { $_ })
    }
})

if (@($variants.Name | Select-Object -Unique).Count -ne $variants.Count) {
    throw 'Variant names must be unique.'
}
$targets = @($variants.Target | Select-Object -Unique)
# variants of one target share one game, switched by console commands, as in
# p2boost. Different targets are different processes, so every capture then
# gets a fresh game of its own, still in ABBA order.
$relaunch = $targets.Count -gt 1

# frame-time source.
function Find-PresentMon {
    # the given path, the environment, PATH, then .tools/.
    $candidates = @($PresentMon, $env:PRESENTMON)
    foreach ($name in 'PresentMon', 'PresentMon-x64', 'PresentMon64') {
        $command = Get-Command $name -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
        if ($command) {
            $candidates += $command.Source
        }
    }
    $candidates += @(Join-Path $repo '.tools/PresentMon.exe')

    # the first one that exists.
    foreach ($candidate in @($candidates | Where-Object { $_ })) {
        if (Test-Path -LiteralPath $candidate) {
            return [IO.Path]::GetFullPath($candidate)
        }
    }
    return ''
}
$presentMonPath = if ($Capture -eq 'presentmon' -and $onWindows) { Find-PresentMon } else { '' }
if ($timeLoads) {
    # loads are timed by the client's own load trace (p2sr_loads).
    if ('stock' -in $targets) {
        throw 'Loads are timed by the client (p2sr_loads), which the stock game lacks; compare with the baseline target or with the fixes switched off.'
    }
    $Capture = 'client'
}

# pick the capture and refuse the pairs that can't work.
if ($Capture -eq 'auto') {
    $Capture = if ($onWindows) { 'counter' } else { 'mesa' }
}
if ($Capture -eq 'presentmon' -and -not $presentMonPath) {
    if ($onWindows) { throw 'PresentMon was not found; see docs/benchmarking.md or pass -PresentMon.' }
    throw 'PresentMon is Windows only; use -Capture mesa.'
}
if ($Capture -eq 'counter' -and -not $onWindows) {
    throw '-Capture counter is Windows only; use -Capture mesa.'
}
if ($Capture -eq 'mesa' -and $onWindows) {
    throw '-Capture mesa is Linux only; use -Capture counter.'
}
if ($Capture -eq 'client' -and 'stock' -in $targets) {
    throw 'The stock game has no client frame-time log; a stock variant needs an outside capture (-Capture counter on Windows, mesa on Linux). See docs/benchmarking.md.'
}

# every client that runs has to be built.
foreach ($target in @($targets | Where-Object { $_ -ne 'stock' })) {
    foreach ($path in (Get-BootPath $target), (Get-CorePath $target)) {
        if (-not (Test-Path -LiteralPath $path)) {
            throw "$path is missing; run scripts/build.ps1 or pass -ClientDirectory / -BaselineClientDirectory."
        }
    }
}

# Mesa's overlay layer, showing nothing: a line in its file for every present,
# with the microseconds since the one before.
$mesaLog = Join-Path $output 'mesa-frames.txt'
$gameEnvironment = @{}
if ($Capture -eq 'mesa') {
    $gameEnvironment.VK_INSTANCE_LAYERS = 'VK_LAYER_MESA_overlay'
    $gameEnvironment.VK_LAYER_MESA_OVERLAY_CONFIG = "output_file=$mesaLog,fps_sampling_period=0,frame_timing=1,no_display=1"
}

# The net console accepts commands from the main menu, unlike RCON, which only
# listens while a server is running. A random password keeps the listener
# private for this run unless -KeepGameOpen needs a known one for
# scripts/lib/invoke-netcon.ps1.
$password = if ($NetconPassword) { $NetconPassword } else { [Guid]::NewGuid().ToString('N') }

function Get-Percentile([double[]]$Sorted, [double]$Fraction) {
    $index = [Math]::Ceiling($Fraction * $Sorted.Count) - 1
    return $Sorted[[Math]::Max(0, [Math]::Min($Sorted.Count - 1, $index))]
}

# the statistics of one capture from its frame times (ms) and, from
# PresentMon, the CPU and GPU busy times.
function Measure-Frames([double[]]$Frames, [double[]]$Cpu, [double[]]$Gpu, [string]$Path) {
    if ($Frames.Count -lt 100) {
        throw "capture $Path contains only $($Frames.Count) frames"
    }
    $sorted = [double[]]@($Frames | Sort-Object)
    $total = ($Frames | Measure-Object -Sum).Sum
    $cpuSorted = [double[]]@($Cpu | Sort-Object)
    $gpuSorted = [double[]]@($Gpu | Sort-Object)
    # 1% low is the average rate of the slowest 1% of frames, which is less
    # noisy than the single p99 sample.
    $slowest = @($sorted | Select-Object -Last ([Math]::Max(1, [int]($sorted.Count / 100))))
    [pscustomobject]@{
        Frames     = $Frames.Count
        AverageFps = 1000.0 * $Frames.Count / $total
        MedianMs   = Get-Percentile $sorted 0.5
        P99Ms      = Get-Percentile $sorted 0.99
        Low1Fps    = 1000.0 * $slowest.Count / ($slowest | Measure-Object -Sum).Sum
        CpuBusyMs  = if ($cpuSorted.Count) { Get-Percentile $cpuSorted 0.5 } else { [double]::NaN }
        GpuBusyMs  = if ($gpuSorted.Count) { Get-Percentile $gpuSorted 0.5 } else { [double]::NaN }
    }
}

function Measure-PresentMonCapture([string]$Path) {
    # only the rows traced since the last capture.
    $rows = @(Import-Csv -LiteralPath $Path)
    # PresentMon cannot time the first present it observes on a swap chain.
    $rows = @($rows | Group-Object SwapChainAddress |
        ForEach-Object { $_.Group | Select-Object -Skip 1 })
    # Tearing down the trace session stalls the game for up to ~120 ms about two
    # seconds before PresentMon exits, so the capture runs longer than measured
    # and only the first $Seconds of frames count.
    if ($rows.Count) {
        $end = [double]$rows[0].CPUStartQPC + $Seconds * [Diagnostics.Stopwatch]::Frequency
        $rows = @($rows | Where-Object { [double]$_.CPUStartQPC -lt $end })
    }
    # --v2_metrics names the present-to-present interval FrameTime.
    $frames = [double[]]@($rows | ForEach-Object { [double]$_.FrameTime } | Where-Object { $_ -gt 0 })
    $cpu = [double[]]@($rows | ForEach-Object { [double]$_.CPUBusy })
    $gpu = [double[]]@($rows | Where-Object { $_.GPUBusy -ne 'NA' } | ForEach-Object { [double]$_.GPUBusy })
    return Measure-Frames $frames $cpu $gpu $Path
}

# lib/frame_times.py's rows: when a frame began, and how long it took.
function Measure-CounterCapture([string]$Path) {
    $frames = [double[]]@(Import-Csv -LiteralPath $Path | ForEach-Object { [double]$_.frame_ms })
    return Measure-Frames $frames @() @() $Path
}

# p2sr_trace 0 writes every frame it kept since the game started
# (qpc,frame_ms,...), so a capture is the rows after the previous one's,
# up to $Seconds of frames.
function Measure-ClientCapture([string]$Path) {
    $rows = @(Import-Csv -LiteralPath $Path | Where-Object { [double]$_.qpc -gt $script:traceQpc })
    if ($rows.Count) {
        $script:traceQpc = [double]$rows[-1].qpc
    }

    # keep the first $Seconds of frames.
    $frames = [Collections.Generic.List[double]]::new()
    $total = 0.0
    foreach ($row in $rows) {
        $total += [double]$row.frame_ms
        if ($total -gt $Seconds * 1000.0) {
            break
        }
        $frames.Add([double]$row.frame_ms)
    }
    return Measure-Frames ([double[]]$frames.ToArray()) @() @() $Path
}

# the presents since the log had $Skip lines: "device, format, fps, frame_timing(us)".
function Measure-MesaCapture([int]$Skip, [string]$Path) {
    $rows = @(Get-Content -LiteralPath $mesaLog | Select-Object -Skip $Skip)
    Set-Content -LiteralPath $Path -Value (@('device, format, fps, frame_timing(us)') + $rows)

    $frames = [double[]]@($rows | ForEach-Object { [double]($_ -split ',')[3] / 1000.0 })
    return Measure-Frames $frames @() @() $Path
}

function Get-Interval([double[]]$Values) {
    $count = $Values.Count
    $mean = ($Values | Measure-Object -Average).Average
    if ($count -lt 2) {
        return [pscustomobject]@{ Mean = $mean; HalfWidth = [double]::NaN }
    }
    $variance = ($Values | ForEach-Object { ($_ - $mean) * ($_ - $mean) } | Measure-Object -Sum).Sum / ($count - 1)
    # Two-sided 95% Student t quantiles for small round counts.
    $studentT = @{ 1 = 12.706; 2 = 4.303; 3 = 3.182; 4 = 2.776; 5 = 2.571; 6 = 2.447; 7 = 2.365; 8 = 2.306; 9 = 2.262 }
    $quantile = if ($studentT.ContainsKey($count - 1)) { $studentT[$count - 1] } else { 2.0 }
    [pscustomobject]@{ Mean = $mean; HalfWidth = $quantile * [Math]::Sqrt($variance / $count) }
}

# extra recording discarded by Measure-PresentMonCapture; see the teardown
# note there.
$captureTail = 3
$script:game = $null
$script:gameTarget = ''
$script:notInFront = [Collections.Generic.List[string]]::new()
$coreHashes = @(foreach ($target in @($targets | Where-Object { $_ -ne 'stock' })) {
    '{0} core SHA-256 `{1}`' -f $target, (Get-FileHash -LiteralPath (Get-CorePath $target) -Algorithm SHA256).Hash
})
$results = [Collections.Generic.List[object]]::new()

# every step goes to bench.log in the results, so a failed run says where.
function Write-BenchLog([string]$Text) {
    $line = '{0} {1}' -f (Get-Date -Format 'HH:mm:ss.fff'), $Text
    Add-Content -LiteralPath (Join-Path $output 'bench.log') -Value $line
}

# the game must never be the user's foreground window; the launcher keeps it
# from being shown or activated, and this proves it.
function Test-Foreground {
    if (-not $script:game) {
        return
    }
    $foreground = Get-ForegroundProcessId
    if ($foreground -and $foreground -ne $script:game.Id -and $foreground -ne $script:game.Root) {
        $script:notInFront.Add((Get-Date -Format 'HH:mm:ss'))
        Write-Warning "The game isn't in front (pid $foreground is)."
    }
}

# starts a game of the given target, loads the map and leaves it ready to
# measure.
function Start-Session([string]$Target) {
    # in front and muted; hidden on Linux (scripts/lib/game_process.ps1).
    $arguments = @($LaunchOption) + @('-nosound', '-netconport', $NetconPort, '-netconpassword', $password)
    $boot = ''
    if ($Target -ne 'stock') {
        $boot = Get-BootPath $Target
        $arguments += @('-p2sr_data', $userData)
    }

    # the log never holds the net console's password.
    $binary = if ($boot) { $boot } else { 'stock' }
    Write-BenchLog ("starting $Target`: $binary $($arguments -join ' ')").Replace($password, '<password>')
    $script:game = Start-BackgroundGame -GameRoot $GameRoot -Boot $boot -ArgumentList $arguments -WaitSeconds $WaitForGameSeconds -Environment $gameEnvironment -FullSpeed
    $script:traceQpc = 0.0
    $script:gameTarget = $Target
    Connect-Netcon -Port $NetconPort -Password $password -Running { Test-BackgroundGameRunning $script:game }
    # The engine finishes executing startup configs a few frames after the
    # listener opens; the echo round-trip proves commands are accepted.
    Invoke-Game @('echo ready') 120 | Out-Null
    Write-BenchLog "net console ready, pid $($script:game.Id)"
    $deadline = (Get-Date).AddSeconds(60)
    while (-not (Resolve-BackgroundGameProcess $script:game)) {
        if ((Get-Date) -gt $deadline) {
            throw 'The game process under the compositor was not found.'
        }
        [Threading.Thread]::Sleep(500)
    }

    # server plugins the user's own configs load (SAR, p2boost, ...) would run
    # in both targets and hide what is measured, so they come out at runtime
    # unless -KeepPlugins says otherwise. What was loaded is kept with the
    # results.
    $plugins = Invoke-Game @('plugin_print')
    $loaded = @([regex]::Matches($plugins, '(?m)^\s*(\d+):\s*"?([^"\r\n]*)') |
        ForEach-Object { [pscustomobject]@{ Index = [int]$_.Groups[1].Value; Name = $_.Groups[2].Value.Trim() } })
    $script:pluginsSeen[$Target] = @($loaded.Name)
    if ($loaded.Count -and -not $KeepPlugins) {
        # SAR's load-time worker must be done before SAR goes (#79).
        if ($PluginSettleSeconds -gt 0) {
            Write-BenchLog "waiting $PluginSettleSeconds s before unloading plugins"
            [Threading.Thread]::Sleep($PluginSettleSeconds * 1000)
        }
        foreach ($plugin in @($loaded | Sort-Object Index -Descending)) {
            Write-BenchLog "plugin_unload $($plugin.Index) ($($plugin.Name))"
            Invoke-Game @("plugin_unload $($plugin.Index)") 30 | Out-Null
        }
        # some plugins (SAR) finish unloading a few frames later.
        $deadline = (Get-Date).AddSeconds(15)
        do {
            [Threading.Thread]::Sleep(250)
            $plugins = Invoke-Game @('plugin_print')
        } while (($plugins -match '(?m)^\s*\d+:') -and (Get-Date) -lt $deadline)
        if ($plugins -match '(?m)^\s*\d+:') {
            throw "Server plugins are still loaded after plugin_unload: $plugins"
        }
    }

    # the client answers p2sr_status; the stock game must not, or it isn't stock.
    $status = Invoke-Game @('p2sr_status')
    $hasClient = $status -notmatch 'Unknown command'
    if ($Target -ne 'stock' -and -not $hasClient) {
        throw "The client didn't load: p2sr_status is unknown. $status"
    }
    if ($Target -eq 'stock' -and $hasClient) {
        throw 'The stock game answered p2sr_status; the client is loaded into it.'
    }
    if ($Target -eq 'client') {
        $script:clientStatus = $status.Trim()
    }

    $loadCommand = if ($SinglePlayer) { "map $Map" } else { "ss_map $Map" }
    Write-BenchLog $loadCommand
    Invoke-Game @($loadCommand) 120 | Out-Null
    $deadline = (Get-Date).AddSeconds(120)
    do {
        [Threading.Thread]::Sleep(1000)
        $status = Invoke-Game @('status') 30
    } until (($status -match "map\s+:\s+$Map\b") -or (Get-Date) -gt $deadline)
    if ($status -notmatch "map\s+:\s+$Map\b") {
        throw "Map $Map did not load."
    }

    Write-BenchLog 'map loaded'
    if ($Capture -eq 'client' -and -not (Test-GameCommand 'p2sr_trace')) {
        throw 'This client build has no p2sr_trace (the frame log of #69 and #72); use -Capture presentmon on Windows.'
    }
}

# the game is ended, not quit: quitting makes the engine write config.cfg and
# its other files into the install on the way out.
function Stop-Session {
    Disconnect-Netcon
    if ($script:game) {
        $exited = -not (Test-BackgroundGameRunning $script:game)
        Write-BenchLog "stopping pid $($script:game.Id)$(if ($exited) { ' (it had already exited)' })"
        Stop-BackgroundGame $script:game
        $script:game = $null
    }
}

# the frame cap a capture runs at. The client lifts fps_max for a load and puts it back a moment after the map
# started, so it is set right before a capture, and read again after the settling.
function Assert-FrameCap {
    $cap = Invoke-Game @('fps_max')
    if ($cap -notmatch ('"fps_max"\s*=\s*"{0}(\.0+)?"' -f $FpsMax)) {
        throw "fps_max isn't $FpsMax for the capture: $cap"
    }
}

function Invoke-Capture($Entry, [int]$Round) {
    # neither is saved to the game's config. a window follows mat_vsync with the client only, so it is off for all.
    Invoke-Game (@("fps_max $FpsMax", 'mat_vsync 0') + @($Entry.Commands)) | Out-Null
    [Threading.Thread]::Sleep([int]($SettleSeconds * 1000))
    Assert-FrameCap
    Test-Foreground
    $name = '{0}-r{1}' -f $Entry.Name, $Round
    Write-BenchLog "capturing $name"
    if ($Capture -eq 'presentmon') {
        $path = Join-Path $output "$name.csv"
        # PresentMon warns on stderr when unelevated; Windows PowerShell would
        # turn that into a terminating error if it were invoked directly.
        $recorder = Start-Process -FilePath $presentMonPath -WindowStyle Hidden -Wait -PassThru -ArgumentList @(
            '--process_id', $script:game.Id, '--output_file', "`"$path`"", '--v2_metrics', '--qpc_time',
            '--stop_existing_session', '--timed', ($Seconds + $captureTail), '--terminate_after_timed', '--no_console_stats')
        if ($recorder.ExitCode -ne 0) {
            throw "PresentMon exited with $($recorder.ExitCode)"
        }
        $metrics = Measure-PresentMonCapture $path
    } elseif ($Capture -eq 'counter') {
        $path = Join-Path $output "$name.csv"
        & python (Join-Path $PSScriptRoot 'lib/frame_times.py') $script:game.Id $Seconds $path
        if ($LASTEXITCODE -ne 0) {
            throw "lib/frame_times.py ended with $LASTEXITCODE"
        }
        $metrics = Measure-CounterCapture $path
    } elseif ($Capture -eq 'mesa') {
        if (-not (Test-Path -LiteralPath $mesaLog)) {
            throw "Mesa's overlay layer isn't in the game: install its 32-bit build (docs/benchmarking.md) or use -Capture client."
        }
        $path = Join-Path $output "$name.csv"
        $before = @(Get-Content -LiteralPath $mesaLog).Count
        [Threading.Thread]::Sleep($Seconds * 1000)
        $metrics = Measure-MesaCapture $before $path
    } else {
        $started = Invoke-Game @('p2sr_trace 1')
        if ($started -notmatch 'tracing frames') {
            throw "p2sr_trace didn't start: $started"
        }
        [Threading.Thread]::Sleep(($Seconds + 1) * 1000)

        # stop, and copy the log the client says it wrote.
        $stopped = Invoke-Game @('p2sr_trace 0') 30
        $match = [regex]::Match($stopped, 'metrics written: ([^\r\n]+)')
        if (-not $match.Success) {
            throw "p2sr_trace didn't write its log: $stopped"
        }
        $path = Join-Path $output "$name.csv"
        Copy-Item -LiteralPath $match.Groups[1].Value.Trim() -Destination $path -Force
        $metrics = Measure-ClientCapture $path
    }
    Test-Foreground
    $metrics | Add-Member Variant $Entry.Name
    $metrics | Add-Member Round $Round
    # a retried capture replaces the one before it.
    [void]$results.RemoveAll([Predicate[object]] { param($row) $row.Variant -eq $Entry.Name -and $row.Round -eq $Round })
    $results.Add($metrics)
    Write-Host ('round {0} {1,-16} {2,8:N1} fps  median {3:N3} ms  1% low {4:N1}' -f
        $Round, $Entry.Name, $metrics.AverageFps, $metrics.MedianMs, $metrics.Low1Fps)
}

# one timed load per scenario. The setup (a map to restart or leave, a save)
# runs untimed; it disconnects first, since a map command straight from
# challenge mode doesn't load. The timed command then goes in one line after
# "p2sr_loads mark", so the client's clock starts as the console runs it.
$loadScenarios = @{
    cm       = @{ Setup = @('p2sr_challenge_mode sp_a1_intro3'); Timed = 'restart_level' }
    elevator = @{ Setup = @('disconnect', 'map sp_a1_intro3'); Timed = 'changelevel sp_a1_intro4' }
    save     = @{ Setup = @('disconnect', 'map sp_a1_intro3', 'save p2sr_bench'); Timed = 'load p2sr_bench' }
    coop     = @{ Setup = @('disconnect', 'ss_map mp_coop_doors'); Timed = 'changelevel mp_coop_race_2' }
}
$loadPattern = 'load \d+ (\S+): total ([\d.-]+) ms, level_end ([\d.-]+), map_loaded ([\d.-]+), frames (\d+), ticks (-?\d+) (-?\d+), cm_start (-?\d+), old level ticks (-?\d+) (-?\d+)'

# how many loads the client's trace has finished, and its newest record.
function Get-LastLoad {
    $text = Invoke-Game @('p2sr_loads last') 30
    $count = [regex]::Match($text, 'loads finished: (\d+)')
    if (-not $count.Success) {
        throw "p2sr_loads didn't answer: $text"
    }
    [pscustomobject]@{ Count = [int]$count.Groups[1].Value; Record = [regex]::Match($text, $loadPattern) }
}

# waits for the trace to finish more than $Count loads.
function Wait-Load([int]$Count, [string]$What) {
    $deadline = (Get-Date).AddSeconds(180)
    do {
        [Threading.Thread]::Sleep(250)
        $last = Get-LastLoad
    } until ($last.Count -gt $Count -or (Get-Date) -gt $deadline)
    if ($last.Count -le $Count) {
        throw "$What didn't finish loading within 180 s."
    }
    return $last
}

function Invoke-Load([string]$Scenario) {
    $plan = $loadScenarios[$Scenario]
    foreach ($command in $plan.Setup) {
        $before = (Get-LastLoad).Count
        Invoke-Game @($command) 120 | Out-Null
        if ($command -eq 'disconnect') {
            [Threading.Thread]::Sleep(1000)
        } elseif ($command -notmatch '^save ') {
            Wait-Load $before $command | Out-Null
        }
    }
    # the level runs a moment first, as it would for a player.
    [Threading.Thread]::Sleep([int](($SettleSeconds + 1) * 1000))
    $before = (Get-LastLoad).Count
    Invoke-Game @("p2sr_loads mark; $($plan.Timed)") 120 | Out-Null
    $last = Wait-Load $before $plan.Timed
    # the challenge mode timer starts a moment after the level does.
    if ($Scenario -eq 'cm') {
        [Threading.Thread]::Sleep(1500)
        $last = Get-LastLoad
    }

    $record = $last.Record
    if (-not $record.Success) {
        throw "p2sr_loads printed no record after $($plan.Timed)."
    }
    [pscustomobject]@{
        Scenario       = $Scenario
        Map            = $record.Groups[1].Value
        TotalMs        = [double]$record.Groups[2].Value
        LevelEndMs     = [double]$record.Groups[3].Value
        MapLoadedMs    = [double]$record.Groups[4].Value
        Frames         = [int]$record.Groups[5].Value
        MapLoadedTick  = [int]$record.Groups[6].Value
        LevelStartTick = [int]$record.Groups[7].Value
        CmStartTick    = [int]$record.Groups[8].Value
        # the old level's ticks between the command and its shutdown, which
        # the fullgame timer still counts.
        OldLevelTicks  = [int]$record.Groups[10].Value - [int]$record.Groups[9].Value
    }
}

# a timed run starts warm: frames run -WarmupSeconds, and every load is done
# once untimed first, so the first round doesn't read the maps from disk.
function Start-Warmup {
    if ($timeLoads) {
        foreach ($scenario in $LoadScenario) {
            Write-BenchLog "warm-up load $scenario"
            Invoke-Load $scenario | Out-Null
        }
    } else {
        [Threading.Thread]::Sleep($WarmupSeconds * 1000)
    }
}

$loadResults = [Collections.Generic.List[object]]::new()
function Invoke-LoadCapture($Entry, [int]$Round) {
    Invoke-Game $Entry.Commands | Out-Null
    foreach ($scenario in $LoadScenario) {
        Test-Foreground
        Write-BenchLog "load $scenario, $($Entry.Name) round $Round"
        $load = Invoke-Load $scenario
        $load | Add-Member Variant $Entry.Name
        $load | Add-Member Round $Round
        [void]$loadResults.RemoveAll([Predicate[object]] { param($row) $row.Variant -eq $Entry.Name -and $row.Round -eq $Round -and $row.Scenario -eq $scenario })
        $loadResults.Add($load)
        Write-Host ('round {0} {1,-10} {2,-8} {3,8:N1} ms  level_end {4:N1}  map_loaded {5:N1}  {6} frames  ticks {7}/{8}  cm {9}  old level +{10}' -f
            $Round, $Entry.Name, $scenario, $load.TotalMs, $load.LevelEndMs, $load.MapLoadedMs, $load.Frames, $load.MapLoadedTick, $load.LevelStartTick, $load.CmStartTick, $load.OldLevelTicks)
    }
}

# a game that dies before its capture is done (a crash while starting, the
# user's configs) is started again, and the summary says so; a capture is
# never kept from a game that died during it.
$script:restarts = [Collections.Generic.List[string]]::new()
function Invoke-WithRetry([scriptblock]$Body, [int]$Attempts = 3) {
    for ($attempt = 1; ; ++$attempt) {
        try {
            & $Body
            return
        } catch {
            # only a game that exited is started again.
            $died = $script:game -and -not (Test-BackgroundGameRunning $script:game)
            if (-not $died -or $attempt -ge $Attempts) {
                throw
            }
            $message = "the $($script:gameTarget) game exited ($($_.Exception.Message)); starting it again"
            Write-Warning $message
            Write-BenchLog $message
            $script:restarts.Add($script:gameTarget)
            Stop-Session
        }
    }
}

$script:clientStatus = ''
$script:pluginsSeen = @{}
try {
    # one game for every capture: start and warm it now.
    if (-not $relaunch) {
        Invoke-WithRetry {
            Start-Session $targets[0]
            if ($WarmupSeconds) {
                Invoke-Game $variants[0].Commands | Out-Null
                Start-Warmup
            }
        }
    }

    for ($round = 1; $round -le $Rounds; ++$round) {
        # Alternate the order every round (ABBA...) so slow drift such as heat
        # or background activity cannot favor one variant.
        $order = if ($round % 2) { $variants } else { $variants[($variants.Count - 1)..0] }
        foreach ($entry in $order) {
            # a fresh game per capture, or the one that is running.
            if ($relaunch) {
                Invoke-WithRetry {
                    Start-Session $entry.Target
                    if ($WarmupSeconds) {
                        Invoke-Game $entry.Commands | Out-Null
                        Start-Warmup
                    }
                    if ($timeLoads) { Invoke-LoadCapture $entry $round } else { Invoke-Capture $entry $round }
                    if ($entry.Target -ne 'stock') {
                        (Invoke-Game @('p2sr_status')).Trim() | Set-Content -LiteralPath (Join-Path $output "p2sr-status-$($entry.Name)-r$round.txt")
                    }
                }
                Stop-Session
            } elseif ($timeLoads) {
                Invoke-LoadCapture $entry $round
            } else {
                Invoke-Capture $entry $round
            }
        }
    }

    # the client's state before and after the rounds shows what was active.
    if ($script:clientStatus) {
        $script:clientStatus | Set-Content -LiteralPath (Join-Path $output 'p2sr-status.txt')
    }
    if (-not $relaunch -and $script:gameTarget -ne 'stock') {
        (Invoke-Game @('p2sr_status')).Trim() | Set-Content -LiteralPath (Join-Path $output 'p2sr-status-after.txt')
    }
} finally {
    if ($KeepGameOpen -and $script:game) {
        Disconnect-Netcon
        Write-Host "The game is still running (pid $($script:game.Id)); net console port $NetconPort, password $password."
    } else {
        Stop-Session
    }
}

# write the results and the summary.
$baseline = $variants[0].Name
$os = if ($onWindows) { 'Windows' } else { 'Linux' }
if ($timeLoads) {
    $loadResults | Select-Object Variant, Round, Scenario, Map, TotalMs, LevelEndMs, MapLoadedMs, Frames, MapLoadedTick, LevelStartTick, CmStartTick, OldLevelTicks |
        Export-Csv -NoTypeInformation -LiteralPath (Join-Path $output 'loads.csv')

    $summary = [Text.StringBuilder]::new()
    [void]$summary.AppendLine("# Load benchmark $(Split-Path -Leaf $output)")
    [void]$summary.AppendLine()
    [void]$summary.AppendLine("$Rounds rounds, $os, $(if ($relaunch) { 'a fresh game per capture' } else { 'one game' })$(if ($coreHashes.Count) { ', ' + ($coreHashes -join ', ') }). A load is timed from its command to the first frame the player controls (p2sr_loads).")
    [void]$summary.AppendLine()
    [void]$summary.AppendLine('| Load | Variant | Total ms (95% CI) | vs baseline (paired 95% CI) | to level_end ms | to map_loaded ms | Frames | old level ticks after the command | level_start tick | CM timer start, ticks after |')
    [void]$summary.AppendLine('|---|---|---:|---:|---:|---:|---:|---|---|---|')

    # one table row per load and variant.
    foreach ($scenario in $LoadScenario) {
        $base = @($loadResults | Where-Object { $_.Variant -eq $baseline -and $_.Scenario -eq $scenario } | Sort-Object Round)
        foreach ($entry in $variants) {
            $rows = @($loadResults | Where-Object { $_.Variant -eq $entry.Name -and $_.Scenario -eq $scenario } | Sort-Object Round)
            if (-not $rows.Count) {
                continue
            }

            # the difference to the baseline is paired by round.
            $total = Get-Interval ([double[]]@($rows.TotalMs))
            $delta = '-'

            if ($entry.Name -ne $baseline) {
                # pair each round with the baseline's load from the same round.
                $paired = [Math]::Min($rows.Count, $base.Count)
                $differences = for ($i = 0; $i -lt $paired; ++$i) { $rows[$i].TotalMs - $base[$i].TotalMs }
                $change = Get-Interval ([double[]]@($differences))
                $delta = '{0:+0;-0} ms +/- {1:N0}' -f $change.Mean, $change.HalfWidth
            }
            $ticks = @($rows.LevelStartTick | Select-Object -Unique) -join ', '
            $old = @($rows.OldLevelTicks | Select-Object -Unique) -join ', '

            # ticks from level_start to the CM timer starting, '-' when it never did.
            $cmTicks = foreach ($row in $rows) {
                if ($row.CmStartTick -ge 0) { $row.CmStartTick - $row.LevelStartTick } else { '-' }
            }
            $cm = @($cmTicks | Select-Object -Unique) -join ', '

            [void]$summary.AppendLine(('| {0} | {1} | {2:N0} +/- {3:N0} | {4} | {5:N0} | {6:N0} | {7:N0} | {8} | {9} | {10} |' -f
                $scenario, $entry.Name, $total.Mean, $total.HalfWidth, $delta,
                ($rows.LevelEndMs | Measure-Object -Average).Average, ($rows.MapLoadedMs | Measure-Object -Average).Average,
                ($rows.Frames | Measure-Object -Average).Average, $old, $ticks, $cm))
        }
    }
    [void]$summary.AppendLine()

    [void]$summary.AppendLine('The fullgame timer counts the old level up to its shutdown (the ticks after the command) and the new one from its level_start tick; the CM timer column counts the ticks from level_start to the CM timer starting. A fix that changed any of them would change timing.')
    foreach ($entry in $variants) {
        [void]$summary.AppendLine("- ``$($entry.Name)`` ($($entry.Target)): ``$($entry.Commands -join '; ')``")
    }
    $summary.ToString() | Set-Content -LiteralPath (Join-Path $output 'summary.md')
    Write-Host
    Write-Host $summary.ToString()
    Write-Host "Results: $output"
    return
}

$results | Select-Object Variant, Round, Frames, AverageFps, MedianMs, P99Ms, Low1Fps, CpuBusyMs, GpuBusyMs |
    Export-Csv -NoTypeInformation -LiteralPath (Join-Path $output 'results.csv')

# the frame time summary: heading, table, then notes.
$summary = [Text.StringBuilder]::new()
[void]$summary.AppendLine("# Benchmark $(Split-Path -Leaf $output)")
[void]$summary.AppendLine()
[void]$summary.AppendLine("Map ``$Map`` ($(if ($SinglePlayer) { 'map' } else { 'ss_map' })), fps_max $FpsMax, $Rounds rounds x $Seconds s, $os, capture $Capture, $(if ($relaunch) { 'a fresh game per capture' } else { 'one game' })$(if ($coreHashes.Count) { ', ' + ($coreHashes -join ', ') }).")
[void]$summary.AppendLine()
[void]$summary.AppendLine('| Variant | Avg FPS (95% CI) | vs baseline (paired 95% CI) | Median ms | 1% low FPS | CPU busy ms | GPU busy ms |')
[void]$summary.AppendLine('|---|---:|---:|---:|---:|---:|---:|')

# one table row per variant.
foreach ($entry in $variants) {
    $rows = @($results | Where-Object Variant -eq $entry.Name | Sort-Object Round)
    $fps = Get-Interval ([double[]]@($rows.AverageFps))
    $delta = '-'
    if ($entry.Name -ne $baseline) {
        $base = @($results | Where-Object Variant -eq $baseline | Sort-Object Round)
        # Pair each round with the baseline from the same round to cancel drift.
        $percentages = for ($i = 0; $i -lt $rows.Count; ++$i) {
            100.0 * ($rows[$i].AverageFps / $base[$i].AverageFps - 1.0)
        }
        $ratios = [double[]]@($percentages)
        $change = Get-Interval $ratios
        $delta = '{0:+0.0;-0.0}% +/- {1:N1}' -f $change.Mean, $change.HalfWidth
    }
    [void]$summary.AppendLine(('| {0} | {1:N1} +/- {2:N1} | {3} | {4:N3} | {5:N1} | {6:N3} | {7:N3} |' -f
        $entry.Name, $fps.Mean, $fps.HalfWidth, $delta,
        ($rows.MedianMs | Measure-Object -Average).Average,
        ($rows.Low1Fps | Measure-Object -Average).Average,
        ($rows.CpuBusyMs | Measure-Object -Average).Average,
        ($rows.GpuBusyMs | Measure-Object -Average).Average))
}
[void]$summary.AppendLine()
foreach ($entry in $variants) {
    [void]$summary.AppendLine("- ``$($entry.Name)`` ($($entry.Target)): ``$($entry.Commands -join '; ')``")
}

foreach ($target in $targets) {
    $names = @($script:pluginsSeen[$target] | Where-Object { $_ })
    if ($names.Count) {
        $what = if ($KeepPlugins) { 'kept loaded' } else { 'unloaded before measuring' }
        [void]$summary.AppendLine("- server plugins the game's configs loaded in ``$target``, $what`: $($names -join ', ')")
    }
}
if ($script:restarts.Count) {
    [void]$summary.AppendLine("- games that exited before their capture finished and were started again: $($script:restarts -join ', ')")
}
if ($script:notInFront.Count) {
    [void]$summary.AppendLine()
    [void]$summary.AppendLine("Warning: the game wasn't in front at $($script:notInFront -join ', ').")
}

$summary.ToString() | Set-Content -LiteralPath (Join-Path $output 'summary.md')
Write-Host
Write-Host $summary.ToString()
Write-Host "Results: $output"
