#!/usr/bin/env pwsh
# modpacks (#230): runs tests/game/modpacks.cfg through scripts/game_test.ps1
# with a user data folder of the test's own holding a modpack "p2sr_test",
# writes the modpack's files while the game runs (see the cfg) and checks
# what p2sr_modpacks printed at each step: the modpack's two files reload
# when it goes on, only the edited texture on Reload, a prop of the modpack's
# model turns from the lab desk into the chamber sign on Reload (#415; both copied
# out of the game's own pak01, which is only read), both material files again
# when it goes off; and that nothing was written into the game folder. Shows
# where the step captures are (logs/modpacks_*.bmp). Exit code 0 when every
# check holds.
#
#   pwsh tests/game/modpacks.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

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
                    $source = if ($archive -eq 0x7fff) { $null } else { Join-Path $Game ('portal2/pak01_{0:D3}.vpk' -f $archive) }
                    if ($source) {
                        $stream = [IO.File]::OpenRead($source)
                        try { $stream.Position = $offset; [void]$stream.Read($bytes, $preload, $length) } finally { $stream.Dispose() }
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
$modelExtensions = @('mdl', 'vvd', 'dx90.vtx', 'vtx', 'phy')
function Write-SwapModel([string]$Model) {
    $files = Read-GameVpkFiles @($modelExtensions | ForEach-Object { "models/$Model.$_" })
    foreach ($extension in $modelExtensions) {
        $bytes = $files["models/$Model.$extension"]
        if (-not $bytes) { throw "models/$Model.$extension isn't in the game's pak01" }
        [IO.File]::WriteAllBytes((Join-Path $models "swap.$extension"), $bytes)
    }
}

# how much of the middle of two captures differs: the share of pixels, 0 to 1.
function Get-CaptureDifference([string]$First, [string]$Second) {
    Add-Type -AssemblyName System.Drawing
    $left = [Drawing.Bitmap]::new($First)
    $right = [Drawing.Bitmap]::new($Second)
    try {
        $changed = 0; $total = 0
        for ($y = [int]($left.Height * 0.2); $y -lt [int]($left.Height * 0.8); $y += 2) {
            for ($x = [int]($left.Width * 0.25); $x -lt [int]($left.Width * 0.75); $x += 2) {
                $a = $left.GetPixel($x, $y); $b = $right.GetPixel($x, $y)
                if ([Math]::Abs($a.R - $b.R) + [Math]::Abs($a.G - $b.G) + [Math]::Abs($a.B - $b.B) -gt 60) { ++$changed }
                ++$total
            }
        }
        return $changed / [Math]::Max($total, 1)
    } finally { $left.Dispose(); $right.Dispose() }
}

# the game folder's files and their write times, to show nothing was written there.
function Get-GameFiles {
    $files = @{}
    Get-ChildItem -LiteralPath $Game -Recurse -File -Force -ErrorAction SilentlyContinue | ForEach-Object { $files[$_.FullName] = $_.LastWriteTimeUtc.Ticks }
    return $files
}

$data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-data-modpacks-' + [guid]::NewGuid().ToString('N'))
$pack = Join-Path $data 'modpacks/p2sr_test/materials/p2sr_test'
New-Item -ItemType Directory -Force -Path $pack | Out-Null
$texture = Join-Path $pack 'solid.vtf'
[IO.File]::WriteAllBytes($texture, (New-SolidVtf 255 0 255))
$models = Join-Path $data 'modpacks/p2sr_test/models/p2sr_test'
New-Item -ItemType Directory -Force -Path $models | Out-Null
Write-SwapModel 'props/lab_desk01/lab_desk01'

$before = Get-GameFiles
$started = Get-Date
$arguments = @{ Script = (Join-Path $PSScriptRoot 'modpacks.cfg'); DataFolder = $data; TimeoutSeconds = 400 }
if ($Build) { $arguments.Build = $Build }
if ($Game) { $arguments.Game = $Game }
$run = Start-Job -ScriptBlock { param($script, $arguments) & $script @arguments 6>&1 | ForEach-Object { "$_" } } -ArgumentList (Join-Path $repo 'scripts/game_test.ps1'), $arguments

# the running game's console log: the newest one in the test profiles.
function Get-ConsoleLines {
    $console = Get-ChildItem -Path (Join-Path ([IO.Path]::GetTempPath()) 'p2sr-test/*/portal2/console.log') -ErrorAction SilentlyContinue |
        Where-Object { $_.LastWriteTime -ge $started } | Sort-Object LastWriteTime | Select-Object -Last 1
    if (-not $console) { return @() }
    # echo leaves a space at the end of its line.
    try { return @([IO.File]::ReadAllLines($console.FullName) | ForEach-Object { $_.Trim() }) } catch { return @() }
}

$material = $null
$edited = $false
$swapped = $false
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
                if ($found.Count -gt 0) { $material = $found[$found.Count - 1].Value.ToLowerInvariant() -replace '\.vmt$', '' }
            }
            if (-not $material) { $material = 'unknown' }
            Write-Host "material under the crosshair: $material"
            $vmt = Join-Path $data "modpacks/p2sr_test/materials/$material.vmt"
            New-Item -ItemType Directory -Force -Path (Split-Path -Parent $vmt) | Out-Null
            Set-Content -LiteralPath $vmt -Encoding ascii -Value "`"UnlitGeneric`"`n{`n`t`"`$basetexture`" `"p2sr_test/solid`"`n}"
        }
        if (-not $edited -and ($lines -contains '[modpacks] edit')) {
            [IO.File]::WriteAllBytes($texture, (New-SolidVtf 0 255 0))
            $edited = $true
            Write-Host 'texture repainted green'
        }
        if (-not $swapped -and ($lines -contains '[modpacks] model swap')) {
            Write-SwapModel 'props/testchambersign'
            $swapped = $true
            Write-Host 'model swapped: the desk''s files replaced by the chamber sign''s'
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
function Get-StepState([string]$step) {
    $at = [array]::IndexOf($lines, "[modpacks] $step")
    if ($at -lt 0) { return '' }
    return ($lines[($at + 1)..([Math]::Min($at + 4, $lines.Count - 1))] -join ' | ')
}
$checks = [ordered]@{
    'a material was found under the crosshair' = $material -and $material -ne 'unknown'
    'on: the modpack is mounted and its 2 files reloaded' = (Get-StepState 'on') -match '1 mounted' -and (Get-StepState 'on') -match 'Reloaded 2 material and texture files'
    'edited: only the repainted texture reloaded' = $edited -and (Get-StepState 'edited') -match 'Reloaded 1 material and texture file\.'
    'model: the swapped model reloaded in the running map, its collision later' = $swapped -and (Get-StepState 'model swapped') -match 'Reloaded every loaded model: 4 model files changed\.' -and
        (Get-StepState 'model swapped') -match '1 collision file \(\.phy\) changes once'
    'off: nothing mounted, both files reloaded' = (Get-StepState 'off') -match '0 mounted' -and (Get-StepState 'off') -match 'Reloaded 2 material and texture files'
    'the game test passed' = $passed
}

# the prop shows the chamber sign now: the middle of the frame changed.
$desk = Join-Path $data 'logs/modpacks_model_desk.bmp'
$sign = Join-Path $data 'logs/modpacks_model_sign.bmp'
$difference = if ((Test-Path -LiteralPath $desk) -and (Test-Path -LiteralPath $sign)) { Get-CaptureDifference $desk $sign } else { 0 }
Write-Host ('model captures differ in {0:P1} of the middle' -f $difference)
$checks['model: the prop in view changed from the desk to the chamber sign'] = $difference -gt 0.02

# nothing new or changed in the game folder but the game's own files.
$after = Get-GameFiles
$written = @($after.Keys | Where-Object { -not $before.ContainsKey($_) -or $before[$_] -ne $after[$_] })
$checks['nothing of the client in the game folder'] = -not ($written | Where-Object { $_ -match '\.(vpk|vmt|vtf|mdl|vvd|vtx|phy)$' -or $_ -match 'p2sr' })
if ($written.Count -gt 0) { Write-Host "the game itself wrote: $($written -join ', ')" }

$failed = $false
foreach ($check in $checks.GetEnumerator()) {
    Write-Host ('{0}: {1}' -f ($(if ($check.Value) { 'ok' } else { 'FAIL' })), $check.Key)
    $failed = $failed -or -not $check.Value
}
Write-Host "steps: on '$(Get-StepState 'on')'; edited '$(Get-StepState 'edited')'; model swapped '$(Get-StepState 'model swapped')'; off '$(Get-StepState 'off')'"
Write-Host "captures in $data/logs (modpacks_stock, _on, _edited, _model_desk, _model_sign, _off .bmp)"
if ($failed) { exit 1 }
exit 0
