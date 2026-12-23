#!/usr/bin/env pwsh
# modpacks: runs modpacks.cfg, writes the modpack's files while the game runs and
# checks what p2sr_modpacks printed at each step. Exit code 0 when every check holds.
#
#   pwsh tests/game/modpacks.ps1 [-Watch | -Players | -Vpk | -TopVpk | -SoundFiles]
param(
    [string]$Build = '',
    [string]$Game = '',
    # keep the run's user data folder (logs, captures) after a pass
    [switch]$KeepData,
    [switch]$Watch,
    [switch]$Players,
    [switch]$Vpk,
    [switch]$TopVpk,
    [switch]$SoundFiles
)

# What it checks, and the cases:
# modpacks: runs tests/game/modpacks.cfg through scripts/game_test.ps1
# with a user data folder of the test's own holding a modpack "p2sr_test",
# writes the modpack's files while the game runs (see the cfg) and checks
# what p2sr_modpacks printed at each step: the modpack's two files reload
# when it goes on, only the edited texture on Reload, twice in a row in the map
# loaded again with the modpack mounted, each colour showing, a prop of the modpack's
# model turns from the lab desk into the chamber sign on Reload (both copied
# out of the game's own pak01, which is only read), a loose sound mounts in the
# running map at its length, a longer one written over it waits for leaving the
# map, and the engine keeps the played one's old length (read from
# `soundlist`: the played beep reads its new length once the change applies), both material files
# again when it goes off; and that nothing was written into the game folder. Shows
# where the step captures are (logs/modpacks_*.bmp). Exit code 0 when every
# check holds.
#
# -Watch runs the same steps with "Apply changes on their own" on and
# every p2sr_modpacks_reload left out of the cfg: each change reloads by
# itself once the files were written.
#
# each change applied in the map restarts the level once, and none in the
# menu: counted from the map loads p2sr_debug_events prints between
# the steps' markers.
#
# -Players and -Vpk are cases of their own, each one hidden run: see
# their blocks below. -TopVpk runs the -Vpk case with each VPK put
# straight into the modpacks folder, a modpack of its own named as the file.
#
# -SoundFiles is a case of its own too: a modpack's sounds that the game hasn't
# played yet, and the game's sound cache left as it was at quit.

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/game_process.ps1')
if (-not $Game) { $Game = Find-GameRoot }

# a 4x4 RGBA8888 VTF (7.2, no mipmaps, no low-res image) of one colour.
function New-SolidVtf([byte]$Red, [byte]$Green, [byte]$Blue) {
    $stream = [IO.MemoryStream]::new()
    $writer = [IO.BinaryWriter]::new($stream)
    $writer.Write([byte[]](0x56, 0x54, 0x46, 0))          # "VTF\0"
    $writer.Write([uint32]7); $writer.Write([uint32]2)    # version 7.2
    $writer.Write([uint32]80)                             # header size
    $writer.Write([uint16]4); $writer.Write([uint16]4)    # width, height
    $writer.Write([uint32](0x100 -bor 0x200))             # no mipmaps, no LOD
    $writer.Write([uint16]1); $writer.Write([uint16]0)    # frames, first frame
    $writer.Write([byte[]](0, 0, 0, 0))
    $writer.Write([single]0.5); $writer.Write([single]0.5); $writer.Write([single]0.5)  # reflectivity
    $writer.Write([byte[]](0, 0, 0, 0))
    $writer.Write([single]1)                              # bumpmap scale
    $writer.Write([uint32]0)                              # RGBA8888
    $writer.Write([byte]1)                                # one mipmap
    $writer.Write([uint32]::MaxValue)                     # no low-res image
    $writer.Write([byte]0); $writer.Write([byte]0)
    $writer.Write([uint16]1)                              # depth
    while ($stream.Length -lt 80) { $writer.Write([byte]0) }
    for ($pixel = 0; $pixel -lt 16; ++$pixel) { $writer.Write([byte[]]($Red, $Green, $Blue, 255)) }
    $writer.Flush()
    return $stream.ToArray()
}

# a 16-bit mono 22050 Hz PCM WAV of a square wave, Samples long.
function New-BeepWav([int]$Samples) {
    $stream = [IO.MemoryStream]::new()
    $writer = [IO.BinaryWriter]::new($stream)
    $writer.Write([Text.Encoding]::ASCII.GetBytes('RIFF')); $writer.Write([uint32](36 + 2 * $Samples))
    $writer.Write([Text.Encoding]::ASCII.GetBytes('WAVEfmt ')); $writer.Write([uint32]16)
    $writer.Write([uint16]1); $writer.Write([uint16]1)          # PCM, mono
    $writer.Write([uint32]22050); $writer.Write([uint32]44100)  # rate, bytes a second
    $writer.Write([uint16]2); $writer.Write([uint16]16)         # block align, bits
    $writer.Write([Text.Encoding]::ASCII.GetBytes('data')); $writer.Write([uint32](2 * $Samples))
    for ($sample = 0; $sample -lt $Samples; ++$sample) {
        $writer.Write([int16]$(if (($sample -shr 5) % 2) { 4000 } else { -4000 }))
    }
    $writer.Flush()
    return $stream.ToArray()
}

# files of the game's own portal2/pak01 (VPK version 1), read only: path -> bytes.
function Read-GameVpkFiles([string[]]$Paths) {
    $directory = [IO.File]::ReadAllBytes((Join-Path $Game 'portal2/pak01_dir.vpk'))
    $treeEnd = 12 + [BitConverter]::ToUInt32($directory, 8)

    # where the reader is in the tree; a table, so the block below moves it.
    $cursor = @{ At = 12 }
    $next = {
        $end = [Array]::IndexOf($directory, [byte]0, $cursor.At)
        $text = [Text.Encoding]::ASCII.GetString($directory, $cursor.At, $end - $cursor.At)
        $cursor.At = $end + 1
        return $text
    }
    $wanted = @{}
    foreach ($path in $Paths) { $wanted[$path] = $true }
    $found = @{}
    while ($true) {
        $extension = & $next; if (-not $extension) { break }
        while ($true) {
            $folder = & $next; if (-not $folder) { break }
            while ($true) {
                $name = & $next; if (-not $name) { break }
                $at = $cursor.At
                $preload = [BitConverter]::ToUInt16($directory, $at + 4)
                $archive = [BitConverter]::ToUInt16($directory, $at + 6)
                $offset = [BitConverter]::ToUInt32($directory, $at + 8)
                $length = [BitConverter]::ToUInt32($directory, $at + 12)
                $data = $at + 18
                $cursor.At = $data + $preload
                $path = "$folder/$name.$extension"
                if (-not $wanted.ContainsKey($path)) { continue }
                $bytes = [byte[]]::new($preload + $length)
                [Array]::Copy($directory, $data, $bytes, 0, $preload)
                if ($length -gt 0) {
                    $source = if ($archive -eq 0x7fff) {
                        $null
                    } else {
                        Join-Path $Game ('portal2/pak01_{0:D3}.vpk' -f $archive)
                    }
                    if ($source) {
                        $stream = [IO.File]::OpenRead($source)
                        try {
                            $stream.Position = $offset; [void]$stream.Read($bytes, $preload, $length)
                        } finally {
                            $stream.Dispose()
                        }
                    } else {
                        [Array]::Copy($directory, $treeEnd + $offset, $bytes, $preload, $length)
                    }
                }
                $found[$path] = $bytes
            }
        }
    }
    return $found
}

# a game model's files written into the modpack as models/p2sr_test/swap.*.
$modelExtensions = @('mdl', 'vvd', 'dx90.vtx', 'vtx')
function Write-SwapModel([string]$Model) {
    $files = Read-GameVpkFiles @($modelExtensions | ForEach-Object { "models/$Model.$_" })
    foreach ($extension in $modelExtensions) {
        $bytes = $files["models/$Model.$extension"]
        if (-not $bytes) { throw "models/$Model.$extension isn't in the game's pak01" }
        [IO.File]::WriteAllBytes((Join-Path $models "swap.$extension"), $bytes)
    }
}

# how much of the prop's footprint two captures differ in, looking only at the
# patch of the frame where the prop spawns (under the crosshair: x 42-58%, y
# 35-60%), so the console text, HUD and timer around it can't count. The prop's
# footprint is every pixel of the patch where either capture differs from Empty, a
# capture of the same scene without the prop; the answer is the share of that
# footprint that differs between the two captures, 0 to 1, and the footprint's
# share of the patch. This doesn't depend on how big the prop is on screen.
function Get-PropChange([string]$Empty, [string]$First, [string]$Second) {
    Add-Type -AssemblyName System.Drawing
    $base = [Drawing.Bitmap]::new($Empty)
    $left = [Drawing.Bitmap]::new($First)
    $right = [Drawing.Bitmap]::new($Second)
    function Test-Far($first, $second) {
        return [Math]::Abs($first.R - $second.R) + [Math]::Abs($first.G - $second.G) + [Math]::Abs($first.B - $second.B) -gt 60
    }
    try {
        $footprint = 0; $changed = 0; $total = 0
        for ($y = [int]($left.Height * 0.35); $y -lt [int]($left.Height * 0.6); $y += 2) {
            for ($x = [int]($left.Width * 0.42); $x -lt [int]($left.Width * 0.58); $x += 2) {
                $baseColour = $base.GetPixel($x, $y); $leftColour = $left.GetPixel($x, $y); $rightColour = $right.GetPixel($x, $y)
                ++$total
                if (-not ((Test-Far $baseColour $leftColour) -or (Test-Far $baseColour $rightColour))) { continue }
                ++$footprint
                if (Test-Far $leftColour $rightColour) { ++$changed }
            }
        }
        return @{ Changed = $changed / [Math]::Max($footprint, 1); Footprint = $footprint / [Math]::Max($total, 1) }
    } finally { $base.Dispose(); $left.Dispose(); $right.Dispose() }
}

# the share of a frame's pixels that are a modpack's pure red, green or blue,
# sampled every 4 pixels.
function Get-ColourShare([string]$Path, [ValidateSet('red', 'green', 'blue')][string]$Colour = 'green') {
    Add-Type -AssemblyName System.Drawing
    $image = [Drawing.Bitmap]::new($Path)
    try {
        $hits = 0; $total = 0
        for ($y = 0; $y -lt $image.Height; $y += 4) {
            for ($x = 0; $x -lt $image.Width; $x += 4) {
                $pixel = $image.GetPixel($x, $y)
                ++$total
                $channels = @{ red = $pixel.R; green = $pixel.G; blue = $pixel.B }
                $others = @($channels.Keys | Where-Object { $_ -ne $Colour } | ForEach-Object { $channels[$_] })
                if ($channels[$Colour] -gt 180 -and $others[0] -lt 90 -and $others[1] -lt 90) { ++$hits }
            }
        }
        return $hits / [Math]::Max($total, 1)
    } finally { $image.Dispose() }
}

# the game folder's files and their write times, to show nothing was written there.
function Get-GameFiles {
    $files = @{}
    Get-ChildItem -LiteralPath $Game -Recurse -File -Force -ErrorAction SilentlyContinue |
        ForEach-Object { $files[$_.FullName] = $_.LastWriteTimeUtc.Ticks }
    return $files
}

# the game's console log while it runs, opened so that the game can write on:
# a reader that shares less makes it lose lines. echo leaves a space at the
# end of its line.
function Read-GameLog([string]$Path) {
    $reader = [IO.StreamReader]::new([IO.FileStream]::new($Path, 'Open', 'Read', 'ReadWrite, Delete'))
    try { return @($reader.ReadToEnd().Split("`n") | ForEach-Object { $_.Trim() }) } finally { $reader.Dispose() }
}

# one hidden run of a cfg written into the run's own data folder; OnLines gets
# the game's console lines while it runs (the wrapper's writes). The console
# log the run kept, and whether it passed.
function Invoke-CaseRun([string]$Data, [string]$Name, [string]$Cfg, [scriptblock]$OnLines = $null) {
    $script = Join-Path $Data "$Name.cfg"
    Set-Content -LiteralPath $script -Encoding ascii -Value $Cfg
    $since = Get-Date
    $arguments = @{ Script = $script; DataFolder = $Data; TimeoutSeconds = 600 }
    if ($Build) { $arguments.Build = $Build }
    if ($Game) { $arguments.Game = $Game }
    $job = Start-Job -ScriptBlock {
        param($script, $arguments) & $script @arguments 6>&1 | ForEach-Object { "$_" }
    } -ArgumentList (Join-Path $repo 'scripts/game_test.ps1'), $arguments
    try {
        while ($OnLines -and $job.State -eq 'Running') {
            $console = Get-ChildItem -Path (
                Join-Path ([IO.Path]::GetTempPath()) 'p2sr-test/*/portal2/console.log'
            ) -ErrorAction SilentlyContinue |
                Where-Object { $_.LastWriteTime -ge $since } | Sort-Object LastWriteTime | Select-Object -Last 1
            if ($console) { try { & $OnLines @(Read-GameLog $console.FullName) } catch { } }
            Start-Sleep -Milliseconds 100
        }
    } finally { Wait-Job $job | Out-Null }
    $output = Receive-Job $job
    $output | ForEach-Object { Write-Host $_ }
    $log = Join-Path $Data 'logs/console.log'
    $lines = if (Test-Path -LiteralPath $log) {
        @(Get-Content -LiteralPath $log | ForEach-Object { $_.Trim() })
    } else {
        @()
    }
    return @{ Passed = ($output | Select-Object -Last 1) -eq 'PASS'; Lines = $lines; Output = $output }
}

# p2sr_modpacks' state lines after a marker, and the level loads between two.
function Get-MarkerState([string[]]$Lines, [string]$Marker) {
    $at = [array]::IndexOf($Lines, $Marker)
    if ($at -lt 0) { return '' }

    # the engine's own errors (a model's checksum while the models reload) may come first
    $state = $Lines[($at + 1)..([Math]::Min($at + 40, $Lines.Count - 1))] |
        Where-Object { $_ -notmatch '^(Error |CModelRenderSystem::)' }
    return (@($state)[0..2] -join ' | ')
}

function Get-MarkerLoads([string[]]$Lines, [string]$From, [string]$To) {
    $start = [array]::IndexOf($Lines, $From)
    $end = [array]::IndexOf($Lines, $To)
    if ($start -lt 0 -or $end -le $start) { return -1 }
    return @($Lines[$start..$end] | Where-Object { $_ -match '^\[p2sr\] event map_loaded ' }).Count
}

# the mean colour distance of two captures in the patch where a prop spawns
# (under the crosshair, as Get-PropChange looks).
function Get-MiddleDifference([string]$First, [string]$Second) {
    Add-Type -AssemblyName System.Drawing
    $left = [Drawing.Bitmap]::new($First)
    $right = [Drawing.Bitmap]::new($Second)
    try {
        $sum = 0; $count = 0
        for ($y = [int]($left.Height * 0.35); $y -lt [int]($left.Height * 0.6); $y += 2) {
            for ($x = [int]($left.Width * 0.42); $x -lt [int]($left.Width * 0.58); $x += 2) {
                $leftColour = $left.GetPixel($x, $y); $rightColour = $right.GetPixel($x, $y)
                $sum += [Math]::Abs($leftColour.R - $rightColour.R) + [Math]::Abs($leftColour.G - $rightColour.G) + [Math]::Abs($leftColour.B - $rightColour.B); ++$count
            }
        }
        return $sum / [Math]::Max($count, 1)
    } finally { $left.Dispose(); $right.Dispose() }
}

function Write-Checks($Checks) {
    $failed = $false
    foreach ($check in $Checks.GetEnumerator()) {
        Write-Host ('{0}: {1}' -f ($(if ($check.Value) { 'ok' } else { 'FAIL' })), $check.Key)
        $failed = $failed -or -not $check.Value
    }
    return -not $failed
}

# a passed case leaves nothing on the disk.
function Remove-RunData {
    if (-not $KeepData) {
        Remove-Item -LiteralPath $data -Recurse -Force -ErrorAction Continue
        Write-Host 'captures removed; -KeepData keeps them'
    }
}

# -Players: a modpack that replaces the player models (Chell by the
# ball bot, the bots by each other: other bones, other sequences) goes on and
# off in a running single player map, with a prop of the ball bot in view, and in the coop
# hub. Each model change applies as the level shuts down for the restart, so
# nothing draws with what an entity took from the old model; the game runs on
# and shows the stock models again.
if ($Players) {
    $data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-data-modpacks-players-' + [guid]::NewGuid().ToString('N'))
    $pack = Join-Path $data 'modpacks/players'
    $parts = @('mdl', 'vvd', 'vtx', 'dx90.vtx')
    $wanted = @(
        $parts | ForEach-Object { "models/player/ballbot/ballbot.$_"; "models/player/eggbot/eggbot.$_" }
    ) + @(
        'materials/models/player/coop_bots/eggbot_shell.vmt'
    )
    $stock = Read-GameVpkFiles $wanted
    $replace = @{
        'chell/player' = 'ballbot/ballbot'; 'ballbot/ballbot' = 'eggbot/eggbot'; 'eggbot/eggbot' = 'ballbot/ballbot'
    }
    foreach ($model in $replace.Keys) {
        foreach ($part in $parts) {
            $target = Join-Path $pack "models/player/$model.$part"
            New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
            [IO.File]::WriteAllBytes($target, $stock["models/player/$($replace[$model]).$part"])
        }
    }
    $vmt = Join-Path $pack 'materials/models/player/coop_bots/ballbot_shell.vmt'
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $vmt) | Out-Null
    [IO.File]::WriteAllBytes($vmt, $stock['materials/models/player/coop_bots/eggbot_shell.vmt'])

    $cfg = @"
p2sr_wait 60
developer 1
p2sr_debug_events 1
p2sr_mode practice
p2sr_feature modpacks
map sp_a1_intro4
p2sr_wait_event map_loaded 120
p2sr_wait_event level_start 60
sv_cheats 1
p2sr_wait 120
prop_dynamic_create player/ballbot/ballbot
p2sr_wait 60
p2sr_test_capture players_stock
p2sr_wait 30
echo [players] sp on
p2sr_modpacks_enable players 1
p2sr_wait_event level_start 120
sv_cheats 1
p2sr_wait 120
prop_dynamic_create player/ballbot/ballbot
p2sr_wait 60
echo [players] sp on done
p2sr_modpacks
p2sr_test_capture players_on
p2sr_wait 30
echo [players] sp off
p2sr_modpacks_page
p2sr_wait 30
p2sr_ui_probe modpacks "toggle(pack.index)"
p2sr_wait_event level_start 120
p2sr_ui_probe modpacks "close()"
sv_cheats 1
p2sr_wait 120
prop_dynamic_create player/ballbot/ballbot
p2sr_wait 60
echo [players] sp off done
p2sr_modpacks
p2sr_test_capture players_off
p2sr_wait 30
disconnect
p2sr_wait 120
ss_map mp_coop_lobby_3
p2sr_wait_event map_loaded 120
p2sr_wait_event level_start 60
p2sr_wait 180
echo [players] hub on
p2sr_modpacks_enable players 1
p2sr_wait_event level_start 120
p2sr_wait 180
echo [players] hub on done
p2sr_modpacks
p2sr_test_capture players_hub_on
echo [players] hub off
p2sr_modpacks_enable players 0
p2sr_wait_event level_start 120
p2sr_wait 180
echo [players] hub off done
p2sr_modpacks
p2sr_test_capture players_hub_off
p2sr_wait 30
p2sr_pass
"@

    $run = Invoke-CaseRun $data 'modpacks_players' $cfg
    $lines = $run.Lines
    $checks = [ordered]@{}
    foreach ($step in 'sp on', 'sp off', 'hub on', 'hub off') {
        $state = Get-MarkerState $lines "[players] $step done"
        Write-Host "$step`: $state"
        $mounted = if ($step -like '*on') { '1 mounted' } else { '0 mounted' }
        $checks["$step`: the models changed as the level shut down for its one restart"] = $state -match $mounted -and
            $state -match 'Reloaded every loaded model: 12 model files changed\.' -and
            $state -match 'Restarted the level so every change shows\.' -and
                (Get-MarkerLoads $lines "[players] $step" "[players] $step done") -eq 1

        # the models changed between the level's end and the next map's load.
        $from = [array]::IndexOf($lines, "[players] $step")
        $end = @(
            $lines[$from..($lines.Count - 1)] |
                Select-String -Pattern '^\[p2sr\] event level_end ' |
                Select-Object -First 1
        )
        $checks["$step`: the level ended before the next load"] = $end.Count -eq 1
    }
    $captures = Join-Path $data 'logs'
    $onDifference = Get-MiddleDifference (
        Join-Path $captures 'players_stock.bmp'
    ) (
        Join-Path $captures 'players_on.bmp'
    )
    $offDifference = Get-MiddleDifference (
        Join-Path $captures 'players_stock.bmp'
    ) (
        Join-Path $captures 'players_off.bmp'
    )
    Write-Host (
        'the ball bot prop against the stock one: {0:N1} with the modpack, {1:N1} after it went off' -f $onDifference,
            $offDifference
    )
    $checks['sp: the ball bot is the stock one again after the modpack went off'] = $offDifference -lt $onDifference / 2
    $checks['the game ran on to the end (no crash)'] = $run.Passed
    Write-Host "captures in $captures (players_stock, _on, _off, _hub_on, _hub_off .bmp)"
    if (Write-Checks $checks) { Remove-RunData; exit 0 }
    exit 1
}

# the CRC-32 a VPK's tree keeps for each file.
function Get-Crc32([byte[]]$Bytes) {
    $crc = [int64][uint32]::MaxValue
    foreach ($byte in $Bytes) {
        $crc = $crc -bxor $byte
        for ($bit = 0; $bit -lt 8; ++$bit) {
            $crc = if ($crc -band 1) { ($crc -shr 1) -bxor [int64]3988292384 } else { $crc -shr 1 }
        }
    }
    return [uint32]($crc -bxor [int64][uint32]::MaxValue)
}

# a version 1 VPK of Files (path in the game's layout -> bytes), as the game's
# own are (docs/re/modpacks.md "The VPK format"): with -Single one file, the
# data after the tree (archive 0x7fff); otherwise a directory file and its
# archive _000. Dir is the single file or the directory file.
function New-Vpk([hashtable]$Files, [switch]$Single) {
    $tree = [IO.MemoryStream]::new(); $treeWriter = [IO.BinaryWriter]::new($tree)
    $archive = [IO.MemoryStream]::new()
    $ascii = [Text.Encoding]::ASCII
    $byExtension = $Files.Keys | Group-Object { [IO.Path]::GetExtension($_).TrimStart('.') }
    foreach ($extension in $byExtension) {
        $treeWriter.Write($ascii.GetBytes($extension.Name + "`0"))
        foreach ($folder in ($extension.Group | Group-Object { ($_ -replace '/[^/]*$', '') })) {
            $treeWriter.Write($ascii.GetBytes($folder.Name + "`0"))
            foreach ($path in $folder.Group) {
                $bytes = $Files[$path]
                $treeWriter.Write($ascii.GetBytes([IO.Path]::GetFileNameWithoutExtension($path) + "`0"))
                $treeWriter.Write([uint32](Get-Crc32 $bytes)); $treeWriter.Write([uint16]0)
                $treeWriter.Write([uint16]$(if ($Single) { 0x7fff } else { 0 }))
                $treeWriter.Write([uint32]$archive.Length); $treeWriter.Write([uint32]$bytes.Length)
                $treeWriter.Write([uint16]0xffff)
                $archive.Write($bytes, 0, $bytes.Length)
            }
            $treeWriter.Write([byte]0)
        }
        $treeWriter.Write([byte]0)
    }
    $treeWriter.Write([byte]0); $treeWriter.Flush()
    $out = [IO.MemoryStream]::new(); $writer = [IO.BinaryWriter]::new($out)
    $writer.Write([uint32]0x55aa1234); $writer.Write([uint32]1); $writer.Write([uint32]$tree.Length)
    $writer.Write($tree.ToArray())
    if ($Single) { $writer.Write($archive.ToArray()) }
    $writer.Flush()
    return @{ Dir = $out.ToArray(); Archive = $archive.ToArray() }
}

# -Vpk: modpacks made of a VPK alone, each over the material under the
# crosshair (sp_a1_intro3, on its end node looking at the floor; an
# UnlitGeneric of one colour): "b_single" a
# single file VPK (red), "a_set" a pak01_dir.vpk with its pak01_000.vpk
# (green), first in the order. In a running map each mounts and shows; the
# set's archive rewritten blue, Reload picks it up once the map is left (a
# modpack's own VPK may stream a sound, so it never comes out in a map);
# switched off, both go when the map is left and the stock wall is back.
# "c_phy", a VPK holding a .phy, is refused. With -TopVpk the same
# VPKs sit straight in the modpacks folder: the modpacks are a_set_dir.vpk
# (with a_set_000.vpk), b_single.vpk and c_phy.vpk.
if ($Vpk -or $TopVpk) {
    $names = if ($TopVpk) {
        @{ Set = 'a_set_dir.vpk'; Single = 'b_single.vpk'; Phy = 'c_phy.vpk' }
    } else {
        @{ Set = 'a_set'; Single = 'b_single'; Phy = 'c_phy' }
    }
    $data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-data-modpacks-vpk-' + [guid]::NewGuid().ToString('N'))
    $state = @{ Material = $null; Edited = $false }
    function Get-WallFiles([string]$Name, [byte]$Red, [byte]$Green, [byte]$Blue) {
        $wall = "materials/$($state.Material).vmt"
        return @{
            $wall = [Text.Encoding]::ASCII.GetBytes("`"UnlitGeneric`"`n{`n`t`"`$basetexture`" `"p2sr_vpk/$Name`"`n}`n")
            "materials/p2sr_vpk/$Name.vtf" = (New-SolidVtf $Red $Green $Blue)
        }
    }
    function Write-Pack([string]$Pack, [string]$Name, $Vpk) {
        $folder = Join-Path $data "modpacks/$Pack"
        if ($TopVpk) {
            # straight in the modpacks folder, named after the modpack.
            $folder = Join-Path $data 'modpacks'
            $Name = $Pack -replace '\.vpk$', ''
        }
        New-Item -ItemType Directory -Force -Path $folder | Out-Null
        if ($Name.EndsWith('_dir')) {
            [IO.File]::WriteAllBytes((Join-Path $folder "$Name.vpk"), $Vpk.Dir)
            [IO.File]::WriteAllBytes((Join-Path $folder ($Name -replace '_dir$', '_000.vpk')), $Vpk.Archive)
        } else {
            [IO.File]::WriteAllBytes((Join-Path $folder "$Name.vpk"), $Vpk.Dir)
        }
    }
    Write-Pack $names.Phy 'c_phy' (New-Vpk @{ 'models/p2sr_vpk/box.phy' = [byte[]](1, 2, 3, 4) } -Single)

    $cfg = @"
p2sr_wait 60
developer 1
p2sr_debug_events 1
p2sr_mode practice
p2sr_feature modpacks
map sp_a1_intro3
p2sr_wait_event map_loaded 120
p2sr_wait_event level_start 60
sv_cheats 1
setpos -1344 3760 -96
setang 30 0 0
p2sr_wait 120
p2sr_test_capture vpk_stock
echo [vpk] crosshair
mat_crosshair
echo [vpk] crosshair end
// the wrapper writes the two VPK modpacks over that material meanwhile.
p2sr_wait 150
p2sr_modpacks_reload
p2sr_wait 60
echo [vpk] listed
p2sr_modpacks
echo [vpk] single
p2sr_modpacks_enable $($names.Single) 1
p2sr_wait_event level_start 120
sv_cheats 1
setpos -1344 3760 -96
setang 30 0 0
p2sr_wait 120
echo [vpk] single done
p2sr_modpacks
p2sr_test_capture vpk_single
echo [vpk] set
p2sr_modpacks_enable $($names.Set) 1
p2sr_wait_event level_start 120
sv_cheats 1
setpos -1344 3760 -96
setang 30 0 0
p2sr_wait 120
echo [vpk] set done
p2sr_modpacks
p2sr_test_capture vpk_set
echo [vpk] edit
// the wrapper rewrites the set's archive blue meanwhile.
p2sr_wait 150
p2sr_modpacks_reload
p2sr_wait 120
echo [vpk] edit waits
p2sr_modpacks
disconnect
p2sr_wait 120
echo [vpk] edit applied
p2sr_modpacks
map sp_a1_intro3
p2sr_wait_event map_loaded 120
p2sr_wait_event level_start 60
sv_cheats 1
setpos -1344 3760 -96
setang 30 0 0
p2sr_wait 120
p2sr_test_capture vpk_edited
echo [vpk] off
p2sr_modpacks_enable $($names.Set) 0
p2sr_modpacks_enable $($names.Single) 0
p2sr_wait 120
echo [vpk] off waits
p2sr_modpacks
disconnect
p2sr_wait 120
echo [vpk] off applied
p2sr_modpacks
map sp_a1_intro3
p2sr_wait_event map_loaded 120
p2sr_wait_event level_start 60
sv_cheats 1
setpos -1344 3760 -96
setang 30 0 0
p2sr_wait 120
p2sr_test_capture vpk_off
p2sr_wait 30
p2sr_pass
"@

    $run = Invoke-CaseRun $data 'modpacks_vpk' $cfg {
        param($lines)
        $start = [array]::IndexOf($lines, '[vpk] crosshair')
        $end = [array]::IndexOf($lines, '[vpk] crosshair end')
        if (-not $state.Material -and $start -ge 0 -and $end -gt $start) {
            # mat_crosshair prints: hit material "metal/black_wall_metal_005a".
            foreach ($line in $lines[($start + 1)..($end - 1)]) {
                $found = [regex]::Matches($line, '([A-Za-z0-9_\-]+(?:/[A-Za-z0-9_\-\.]+)+)')
                if ($found.Count -gt 0) {
                    $state.Material = $found[$found.Count - 1].Value.ToLowerInvariant() -replace '\.vmt$', ''
                }
            }
            if (-not $state.Material) { $state.Material = 'unknown' }
            Write-Pack $names.Single 'Single' (New-Vpk (Get-WallFiles 'single' 255 0 0) -Single)
            Write-Pack $names.Set 'pak01_dir' (New-Vpk (Get-WallFiles 'set' 0 255 0))
        }
        if (-not $state.Edited -and ($lines -contains '[vpk] edit')) {
            Write-Pack $names.Set 'pak01_dir' (New-Vpk (Get-WallFiles 'set' 0 0 255))
            $state.Edited = $true
        }
    }
    $lines = $run.Lines
    $checks = [ordered]@{}
    Write-Host "material under the crosshair: $($state.Material)"
    $checks['a material was found under the crosshair'] = $state.Material -and $state.Material -ne 'unknown'
    $listed = Get-MarkerState $lines '[vpk] listed'
    Write-Host "listed: $listed"
    $phy = @($lines | Where-Object { $_ -like "$($names.Phy): *" } | Select-Object -First 1)
    Write-Host "$($names.Phy): $phy"
    $checks['a VPK holding a .phy is refused'] = "$phy" -match 'contains collision files \(\.phy\), which modpacks can''t change: models/p2sr_vpk/box\.phy'
    $steps = [ordered]@{
        'single done' = '1 mounted'
        'set done' = '2 mounted'
        'edit waits' = '2 mounted'
        'edit applied' = '2 mounted'
        'off waits' = '2 mounted'
        'off applied' = '0 mounted'
    }
    foreach ($step in $steps.Keys) {
        $text = Get-MarkerState $lines "[vpk] $step"
        Write-Host "$step`: $text"
        $checks["$step`: $($steps[$step])"] = $text -match $steps[$step]
    }
    $checks['single, set: mounted in the running map, the wall reloaded'] = (
        Get-MarkerState $lines '[vpk] single done'
    ) -match 'Reloaded 2 material and texture files' -and
        (Get-MarkerState $lines '[vpk] set done') -match 'Reloaded 2 material and texture files'
    $checks['edit, off: wait for leaving the map, then apply in the menu'] = (
        Get-MarkerState $lines '[vpk] edit waits'
    ) -match 'Applies when you leave the map' -and
        (Get-MarkerState $lines '[vpk] off waits') -match 'Applies when you leave the map' -and
            (Get-MarkerState $lines '[vpk] edit applied') -notmatch 'Applies when' -and
        (Get-MarkerState $lines '[vpk] off applied') -notmatch 'Applies when'
    $captures = Join-Path $data 'logs'
    $share = [ordered]@{}
    foreach ($capture in 'stock', 'single', 'set', 'edited', 'off') {
        $path = Join-Path $captures "vpk_$capture.bmp"
        $share[$capture] = if (Test-Path -LiteralPath $path) {
            @{
                red = Get-ColourShare $path 'red'
                green = Get-ColourShare $path 'green'
                blue = Get-ColourShare $path 'blue'
            }
        } else {
            @{ red = 1; green = 1; blue = 1 }
        }
        Write-Host (
            '{0}: red {1:P1}, green {2:P1}, blue {3:P1}' -f $capture, $share[$capture].red, $share[$capture].green,
                $share[$capture].blue
        )
    }
    $checks['single: its red wall shows'] = $share['single'].red -gt 0.005
    $checks['set: first in the order, its green wall shows'] = $share['set'].green -gt 0.005 -and
        $share['set'].red -lt 0.001
    $checks['edited: the rewritten set''s blue shows after Reload'] = $state.Edited -and
        $share['edited'].blue -gt 0.005 -and
        $share['edited'].green -lt 0.001
    $checks['off: the stock wall is back'] = $share['off'].red -lt 0.001 -and
        $share['off'].green -lt 0.001 -and
        $share['off'].blue -lt 0.001
    $checks['the game ran on to the end (no crash)'] = $run.Passed
    Write-Host "captures in $captures (vpk_stock, _single, _set, _edited, _off .bmp)"
    if (Write-Checks $checks) { Remove-RunData; exit 0 }
    exit 1
}

# -SoundFiles: a new sound file and two of the game's own replaced, one the game
# has played before the modpack goes on and one it hasn't. each has to play at
# the modpack's length. the game quits by itself with the modpack on, which is
# when the engine would save a changed sound cache into its own folder.
if ($SoundFiles) {
    $data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-data-modpacks-' + [guid]::NewGuid().ToString('N'))
    $lengths = [ordered]@{
        'p2sr_test/beep.wav' = 2205
        'buttons/button_synth_negative_01.wav' = 4410
        'buttons/button_synth_positive_01.wav' = 8820
    }
    foreach ($name in $lengths.Keys) {
        $file = Join-Path $data "modpacks/p2sr_test/sound/$name"
        New-Item -ItemType Directory -Force -Path (Split-Path -Parent $file) | Out-Null
        [IO.File]::WriteAllBytes($file, (New-BeepWav $lengths[$name]))
    }
    $cfg = @'
p2sr_wait 60
play buttons/button_synth_negative_01.wav
p2sr_wait 90
p2sr_mode practice
p2sr_feature modpacks
p2sr_modpacks_enable p2sr_test 1
p2sr_wait 240
play p2sr_test/beep.wav
play buttons/button_synth_negative_01.wav
play buttons/button_synth_positive_01.wav
p2sr_wait 60
echo [sounds] played
soundlist
echo [sounds] end
quit
p2sr_wait 600
p2sr_fail the game didn't quit
'@

    $run = Invoke-CaseRun $data 'sounds' $cfg
    $start = [array]::IndexOf($run.Lines, '[sounds] played')
    $end = [array]::IndexOf($run.Lines, '[sounds] end')
    $played = if ($start -ge 0 -and $end -gt $start) { $run.Lines[$start..$end] } else { @() }
    $checks = [ordered]@{}
    foreach ($name in $lengths.Keys) {
        $listed = $played |
            ForEach-Object { [regex]::Match($_, '(\d+)\s*:\s*' + [regex]::Escape($name.Replace('/', '\')) + '$') } |
            Where-Object Success |
            Select-Object -First 1
        $length = if ($listed) { [int]$listed.Groups[1].Value } else { 0 }
        $checks["$name plays at the modpack's length ($length)"] = $length -eq 2 * $lengths[$name]
    }
    $checks['the game quit by itself'] = "$($run.Output | Select-Object -Last 1)" -match 'test: quit'
    $checks['the game left its sound cache as it was'] = -not ($run.Output -match 'rewrote its sound cache')
    if (Write-Checks $checks) { exit 0 }
    exit 1
}

$data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-data-modpacks-' + [guid]::NewGuid().ToString('N'))
$pack = Join-Path $data 'modpacks/p2sr_test/materials/p2sr_test'
New-Item -ItemType Directory -Force -Path $pack | Out-Null
$texture = Join-Path $pack 'solid.vtf'
[IO.File]::WriteAllBytes($texture, (New-SolidVtf 255 0 255))
$models = Join-Path $data 'modpacks/p2sr_test/models/p2sr_test'
New-Item -ItemType Directory -Force -Path $models | Out-Null
Write-SwapModel 'props/lab_desk01/lab_desk01'

$script = Join-Path $PSScriptRoot 'modpacks.cfg'
if ($Watch) {
    # the watch on before anything is written, and no Reload anywhere.
    $script = Join-Path $data 'modpacks_watch.cfg'
    $text = (
        Get-Content -LiteralPath (Join-Path $PSScriptRoot 'modpacks.cfg') |
            Where-Object { $_.Trim() -ne 'p2sr_modpacks_reload' }
    ) -join "`n"
    $text = $text -replace '(?m)^p2sr_feature modpacks$', "p2sr_feature modpacks`np2sr_modpacks_watch 1"
    Set-Content -LiteralPath $script -Encoding ascii -Value $text
}

$before = Get-GameFiles
$started = Get-Date
$arguments = @{ Script = $script; DataFolder = $data; TimeoutSeconds = 600 }
if ($Build) { $arguments.Build = $Build }
if ($Game) { $arguments.Game = $Game }
$run = Start-Job -ScriptBlock {
    param($script, $arguments) & $script @arguments 6>&1 | ForEach-Object { "$_" }
} -ArgumentList (Join-Path $repo 'scripts/game_test.ps1'), $arguments

# the running game's console log: the newest one in the test profiles.
function Get-ConsoleLines {
    $console = Get-ChildItem -Path (
        Join-Path ([IO.Path]::GetTempPath()) 'p2sr-test/*/portal2/console.log'
    ) -ErrorAction SilentlyContinue |
        Where-Object { $_.LastWriteTime -ge $started } | Sort-Object LastWriteTime | Select-Object -Last 1
    if (-not $console) { return @() }
    try { return @(Read-GameLog $console.FullName) } catch { return @() }
}

$sounds = Join-Path $data 'modpacks/p2sr_test/sound/p2sr_test'
$beep = Join-Path $sounds 'beep.wav'
$shortBeep = 2205
$longBeep = 8820

$material = $null
$edited = $false
$editedAgain = $false
$swapped = $false
$sounded = $false
$resounded = $false

# the game closes only through game_test.ps1, so this waits for it whatever happens here.
try {
    while ($run.State -eq 'Running') {
        $lines = @(Get-ConsoleLines)
        $start = [array]::IndexOf($lines, '[modpacks] crosshair')
        $end = [array]::IndexOf($lines, '[modpacks] crosshair end')
        if (-not $material -and $start -ge 0 -and $end -gt $start) {
            # mat_crosshair prints: hit material "metal/black_wall_metal_005a".
            foreach ($line in $lines[($start + 1)..($end - 1)]) {
                $found = [regex]::Matches($line, '([A-Za-z0-9_\-]+(?:/[A-Za-z0-9_\-\.]+)+)')
                if ($found.Count -gt 0) {
                    $material = $found[$found.Count - 1].Value.ToLowerInvariant() -replace '\.vmt$', ''
                }
            }
            if (-not $material) { $material = 'unknown' }
            Write-Host "material under the crosshair: $material"
            $vmt = Join-Path $data "modpacks/p2sr_test/materials/$material.vmt"
            New-Item -ItemType Directory -Force -Path (Split-Path -Parent $vmt) | Out-Null
            Set-Content -LiteralPath $vmt -Encoding ascii -Value "`"UnlitGeneric`"`n{`n`t`"`$basetexture`" `"p2sr_test/solid`"`n}"
        }
        if (-not $edited -and ($lines -contains '[modpacks] edit')) {
            [IO.File]::WriteAllBytes($texture, (New-SolidVtf 0 0 255))
            $edited = $true
            Write-Host 'texture repainted blue'
        }
        if (-not $editedAgain -and ($lines -contains '[modpacks] edit again')) {
            [IO.File]::WriteAllBytes($texture, (New-SolidVtf 0 255 0))
            $editedAgain = $true
            Write-Host 'texture repainted green'
        }
        if (-not $swapped -and ($lines -contains '[modpacks] model swap')) {
            Write-SwapModel 'props/testchambersign'
            $swapped = $true
            Write-Host 'model swapped: the desk''s files replaced by the chamber sign''s'
        }
        if (-not $sounded -and ($lines -contains '[modpacks] sound')) {
            New-Item -ItemType Directory -Force -Path $sounds | Out-Null
            [IO.File]::WriteAllBytes($beep, (New-BeepWav $shortBeep))
            $sounded = $true
            Write-Host "sound written: $shortBeep samples"
        }
        if (-not $resounded -and ($lines -contains '[modpacks] sound edit')) {
            [IO.File]::WriteAllBytes($beep, (New-BeepWav $longBeep))
            $resounded = $true
            Write-Host "sound rewritten: $longBeep samples"
        }
        Start-Sleep -Milliseconds 100
    }
} finally {
    Wait-Job $run | Out-Null
}

$output = Receive-Job $run
$output | ForEach-Object { Write-Host $_ }
$passed = ($output | Select-Object -Last 1) -eq 'PASS'

# what p2sr_modpacks printed after each step.
$console = Join-Path $data 'logs/console.log'
$lines = @()
if (Test-Path -LiteralPath $console) { $lines = @(Get-Content -LiteralPath $console | ForEach-Object { $_.Trim() }) }
$gameLines = @(Get-ConsoleLines)

# the number soundlist prints for the test's beep between two markers.
function Get-BeepLength([string]$step) {
    foreach ($source in @($lines, $gameLines)) {
        $start = [array]::IndexOf($source, "[modpacks] soundlist $step")
        $end = [array]::IndexOf($source, "[modpacks] soundlist $step end")
        if ($start -lt 0 -or $end -le $start) { continue }
        foreach ($line in $source[($start + 1)..($end - 1)]) {
            $found = [regex]::Match($line, '(\d+)\s*:\s*p2sr_test[\\/]beep\.wav')
            if ($found.Success) { return [int]$found.Groups[1].Value }
        }
    }
    return 0
}

# p2sr_modpacks' lines after a step's marker. the game's own lines (a disconnect's,
# say) may come between, so they start at the first "modpacks:" line after it.
function Get-StepState([string]$step) {
    $at = [array]::IndexOf($lines, "[modpacks] $step")
    if ($at -lt 0) { return '' }
    $from = $at + 1
    for ($index = $at + 1; $index -lt [Math]::Min($at + 40, $lines.Count); ++$index) {
        if ($lines[$index] -like '[[]modpacks]*') { break }
        if ($lines[$index] -like 'modpacks: *') { $from = $index; break }
    }
    return ($lines[$from..([Math]::Min($from + 3, $lines.Count - 1))] -join ' | ')
}

# the level loads between two markers: p2sr_debug_events' map_loaded lines.
function Get-LoadCount([string]$from, [string]$to) {
    $start = [array]::IndexOf($lines, "[modpacks] $from")
    $end = [array]::IndexOf($lines, "[modpacks] $to")
    if ($start -lt 0 -or $end -le $start) { return -1 }
    return @($lines[$start..$end] | Where-Object { $_ -match '^\[p2sr\] event map_loaded ' }).Count
}

$restarts = [ordered]@{
    'on' = Get-LoadCount 'crosshair end' 'on'
    'edited' = Get-LoadCount 'edit' 'edited'
    'edited again' = Get-LoadCount 'edit again' 'edited again'
    'model swapped' = Get-LoadCount 'model swap' 'model swapped'
    'unloaded' = Get-LoadCount 'unload' 'unloaded'
    'loaded again' = Get-LoadCount 'unloaded' 'loaded again'
    'sound on' = Get-LoadCount 'sound' 'sound on'
    'between the steps' = Get-LoadCount 'crosshair end' 'sound waiting'
    'sound waiting, then the menu' = Get-LoadCount 'sound edit' 'sound applied'
}

Write-Host ('level loads: ' + (($restarts.GetEnumerator() | ForEach-Object { "$($_.Key) $($_.Value)" }) -join ', '))

$checks = [ordered]@{
    'each change applied in the map restarted the level once (#503)' = $restarts['on'] -eq 1 -and
        $restarts['edited'] -eq 1 -and
        $restarts['edited again'] -eq 1 -and
        $restarts['model swapped'] -eq 1 -and
        $restarts['unloaded'] -eq 1 -and
            $restarts['loaded again'] -eq 1 -and
            $restarts['sound on'] -eq 1 -and
            $restarts['between the steps'] -eq 8
    'a change that waits for leaving the map, and the menu, restart nothing (#503)' = $restarts['sound waiting, then the menu'] -eq 0
    'edited: the page says the level restarted (#503)' = (
        Get-StepState 'edited'
    ) -match 'Restarted the level so every change shows\.'
    'a material was found under the crosshair' = $material -and $material -ne 'unknown'
    'on: the modpack is mounted and its 2 files reloaded' = (Get-StepState 'on') -match '1 mounted' -and
        (Get-StepState 'on') -match 'Reloaded 2 material and texture files'
    'edited twice in the map loaded with the modpack: only the repainted texture reloaded each time (#519)' = $edited -and
        $editedAgain -and
        (Get-StepState 'reloaded map') -match '1 mounted' -and
            (Get-StepState 'edited') -match 'Reloaded 1 material and texture file\.' -and
        (Get-StepState 'edited again') -match 'Reloaded 1 material and texture file\.'
    'model: the swapped model reloaded in the running map' = $swapped -and
        (Get-StepState 'model swapped') -match 'Reloaded every loaded model: 4 model files changed\.'
    'unloaded in the running map: nothing mounted, both files and the model reloaded, the map plays on (#488)' = (
        Get-StepState 'unloaded'
    ) -match '0 mounted' -and
        (Get-StepState 'unloaded') -match 'Reloaded 2 material and texture files\. Reloaded every loaded model' -and
            (Get-StepState 'loaded again') -match '1 mounted'
    'sound: the loose sound mounted in the running map' = $sounded -and
        (Get-StepState 'sound on') -match '1 sound file changes the first time'

    'sound: replacing it waits for leaving the map' = $resounded -and
        (Get-StepState 'sound waiting') -match 'Applies when you leave the map'
    'sound: applied once the map is left, the played one reloaded' = (
        Get-StepState 'sound applied'
    ) -match 'Reloaded 1 played sound file'
    'off: nothing mounted, both files reloaded' = (Get-StepState 'off') -match '0 mounted' -and
        (Get-StepState 'off') -match 'Reloaded 2 material and texture files'
    'the game test passed' = $passed
}

# the first play read the modpack's beep (2 bytes a sample); the played one
# reads its new length once the change applied (docs/re/modpacks.md "Sounds").
$firstBeep = Get-BeepLength 'first'
$secondBeep = Get-BeepLength 'second'
Write-Host "soundlist: the beep was $firstBeep, then $secondBeep"
$checks['sound: the first play reads the modpack''s beep, the played one its new length after the change (#459)'] = $firstBeep -eq 2 * $shortBeep -and
    $secondBeep -eq 2 * $longBeep

# the prop shows the chamber sign now: most of what the prop covers changed
# (the edited capture is the same scene before the prop came in).
$empty = Join-Path $data 'logs/modpacks_edited.bmp'
$desk = Join-Path $data 'logs/modpacks_model_desk.bmp'
$sign = Join-Path $data 'logs/modpacks_model_sign.bmp'
$change = @{ Changed = 0; Footprint = 0 }
if ((Test-Path -LiteralPath $empty) -and (Test-Path -LiteralPath $desk) -and (Test-Path -LiteralPath $sign)) {
    $change = Get-PropChange $empty $desk $sign
}

Write-Host (
    'the prop covers {0:P1} of the patch around it; {1:P1} of that differs between the desk and the sign' -f $change.Footprint,
        $change.Changed
)
$checks['model: the prop in view changed from the desk to the chamber sign'] = $change.Footprint -gt 0.03 -and
    $change.Changed -gt 0.5


# the two edits in the map loaded with the modpack: blue, then green.
$first = Join-Path $data 'logs/modpacks_edited_first.bmp'
$blueFirst = if (Test-Path -LiteralPath $first) { Get-ColourShare $first 'blue' } else { 0 }
$greenSecond = if (Test-Path -LiteralPath $empty) { Get-ColourShare $empty } else { 0 }
Write-Host ('the first edit''s blue covers {0:P1} of the frame, the second''s green {1:P1}' -f $blueFirst, $greenSecond)
$checks['edited twice: the wall shows each new colour (#519)'] = $blueFirst -gt 0.005 -and $greenSecond -gt 0.005

# switched off in the map: the modpack's green wall is gone again.
$unloaded = Join-Path $data 'logs/modpacks_unloaded.bmp'
$greenBefore = if (Test-Path -LiteralPath $empty) { Get-ColourShare $empty } else { 0 }
$greenAfter = if (Test-Path -LiteralPath $unloaded) { Get-ColourShare $unloaded } else { 1 }
Write-Host (
    'the modpack''s green covers {0:P1} of the frame before switching it off, {1:P1} after' -f $greenBefore, $greenAfter
)
$checks['unloaded: the stock wall is back in the running map (#488)'] = $greenBefore -gt 0.005 -and
    $greenAfter -lt 0.001

# nothing new or changed in the game folder but the game's own files.
$after = Get-GameFiles
$written = @($after.Keys | Where-Object { -not $before.ContainsKey($_) -or $before[$_] -ne $after[$_] })
$checks['nothing of the client in the game folder'] = -not (
    $written | Where-Object { $_ -match '\.(vpk|vmt|vtf|mdl|vvd|vtx|phy|wav)$' -or $_ -match 'p2sr' }
)
if ($written.Count -gt 0) { Write-Host "the game itself wrote: $($written -join ', ')" }

$failed = $false
foreach ($check in $checks.GetEnumerator()) {
    Write-Host ('{0}: {1}' -f ($(if ($check.Value) { 'ok' } else { 'FAIL' })), $check.Key)
    $failed = $failed -or -not $check.Value
}

Write-Host "steps: on '$(Get-StepState 'on')'; edited '$(Get-StepState 'edited')'; model swapped '$(Get-StepState 'model swapped')'; sound on '$(Get-StepState 'sound on')'; sound waiting '$(Get-StepState 'sound waiting')'; sound applied '$(Get-StepState 'sound applied')'; off '$(Get-StepState 'off')'"
Write-Host "captures in $data/logs (modpacks_stock, _on, _edited, _model_desk, _model_sign, _off .bmp)"
if ($failed) { exit 1 }
Remove-RunData
exit 0
