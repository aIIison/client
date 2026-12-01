#!/usr/bin/env pwsh
# modpacks (#230): runs tests/game/modpacks.cfg through scripts/game_test.ps1
# with a user data folder of the test's own holding a modpack "p2sr_test",
# writes the modpack's files while the game runs (see the cfg) and checks
# what p2sr_modpacks printed at each step: the modpack's two files reload
# when it goes on, only the edited texture on Reload, both again when it goes
# off; and that nothing was written into the game folder. Shows where the
# step captures are (logs/modpacks_*.bmp). Exit code 0 when every check holds.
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
    'off: nothing mounted, both files reloaded' = (Get-StepState 'off') -match '0 mounted' -and (Get-StepState 'off') -match 'Reloaded 2 material and texture files'
    'the game test passed' = $passed
}

# nothing new or changed in the game folder but the game's own files.
$after = Get-GameFiles
$written = @($after.Keys | Where-Object { -not $before.ContainsKey($_) -or $before[$_] -ne $after[$_] })
$checks['nothing of the client in the game folder'] = -not ($written | Where-Object { $_ -match '\.(vpk|vmt|vtf)$' -or $_ -match 'p2sr' })
if ($written.Count -gt 0) { Write-Host "the game itself wrote: $($written -join ', ')" }

$failed = $false
foreach ($check in $checks.GetEnumerator()) {
    Write-Host ('{0}: {1}' -f ($(if ($check.Value) { 'ok' } else { 'FAIL' })), $check.Key)
    $failed = $failed -or -not $check.Value
}
Write-Host "steps: on '$(Get-StepState 'on')'; edited '$(Get-StepState 'edited')'; off '$(Get-StepState 'off')'"
Write-Host "captures in $data/logs (modpacks_stock, _on, _edited, _off .bmp)"
if ($failed) { exit 1 }
exit 0
