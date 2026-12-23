param(
    [switch]$Check
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot

# one version, local and CI: other versions break lines differently.
$version = '19.1.5'
$candidates = @(Get-Command clang-format -All -ErrorAction SilentlyContinue | ForEach-Object Source)
if (-not $IsLinux) {
    $candidates += @(Get-ChildItem 'C:\Program Files\Microsoft Visual Studio\2022\*\VC\Tools\Llvm\bin\clang-format.exe' `
        -ErrorAction SilentlyContinue | ForEach-Object FullName)
}
$clangFormatPath = $null
$found = @()
foreach ($candidate in $candidates) {
    $reported = "$(& $candidate --version)"
    if ($reported -match "version $([regex]::Escape($version))(\s|$)") {
        $clangFormatPath = $candidate
        break
    }
    $found += "$candidate ($reported)"
}
if (-not $clangFormatPath) {
    $others = if ($found) { " Found only: $($found -join '; ')." } else { '' }
    throw "clang-format $version was not found; install it with: pip install clang-format==$version.$others"
}

# third_party is vendored as-is and never formatted.
$roots = 'src', 'sdk', 'tests', 'tools', 'examples' |
    ForEach-Object { Join-Path $repo $_ } |
    Where-Object { Test-Path -LiteralPath $_ }
# left as they are while another branch works in them; delete the list once it is merged.
$skip = 'src/core/client', 'src/features/coop/', 'src/features/console/', 'src/features/custom_actions/',
    'src/features/demo_files/', 'src/features/demos/', 'src/features/game_options/', 'src/features/modpacks/',
    'src/features/recorded_partner/', 'src/features/settings/', 'src/fixes/fixes.cpp',
    'src/fixes/fps/queued_frames.', 'src/mods/', 'src/os/snapshot_memory_linux.cpp', 'src/ui/ui_bind.h'
$files = @(Get-ChildItem $roots -Recurse -File |
    Where-Object { $_.Extension -in '.c', '.cpp', '.hpp', '.h' } |
    Where-Object {
        $path = $_.FullName.Substring($repo.Length + 1).Replace('\', '/')
        -not ($skip | Where-Object { $path.StartsWith($_) })
    })
if (-not $files) { return }

# in batches: all paths together are longer than a Windows command line.
$mode = @(if ($Check) { '--dry-run', '--Werror' } else { '-i' })
$failed = $false
for ($first = 0; $first -lt $files.Count; $first += 100) {
    $batch = $files[$first..([Math]::Min($first + 100, $files.Count) - 1)]
    & $clangFormatPath @mode @($batch.FullName)
    if ($LASTEXITCODE -ne 0) { $failed = $true }
}
if ($failed) { throw 'clang-format failed' }

# clang-format leaves some lines over the limit: comments, strings, and code its own alignment
# pushed out. raw strings and clang-format off regions (signatures, tables) are excepted.
if ($Check) {
    $long = foreach ($file in $files) {
        $path = $file.FullName.Substring($repo.Length + 1).Replace('\', '/')
        if ($path.StartsWith('sdk/')) { continue }  # its own .clang-format: no limit
        $off = $false
        $rawEnd = $null
        $number = 0
        foreach ($line in [IO.File]::ReadAllLines($file.FullName)) {
            $number++
            if ($line.Contains('clang-format off')) { $off = $true }
            if ($line.Contains('clang-format on')) { $off = $false }
            $raw = $null -ne $rawEnd
            if ($raw) {
                if ($line.Contains($rawEnd)) { $rawEnd = $null }
            } elseif ($line -cmatch 'R"([^()\\\s"]*)\(') {
                $raw = $true
                $end = ")$($Matches[1])`""
                if (-not $line.Contains($end)) { $rawEnd = $end }
            }
            if ($off -or $raw -or $line.Length -le 30) { continue }
            # a tab is 4 columns.
            $width = $line.Length + 3 * ($line.Length - $line.Replace("`t", '').Length)
            if ($width -gt 120) { "${path}:${number}: $width columns" }
        }
    }
    if ($long) { throw "lines over 120 columns:`n$($long -join "`n")" }
}
