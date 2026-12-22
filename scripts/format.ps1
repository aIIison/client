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
$skip = 'src/engine/savestates/', 'src/engine/bridge/coop_bridge.cpp', 'src/engine/bridge/online_guest.',
    'src/engine/bridge/savestate_service.', 'src/platform/raw_mouse.', 'src/platform/signatures_linux.cpp',
    'src/os/raw_input', 'tests/test_viewsnaps.cpp', 'tests/test_fixes.cpp', 'tests/test_os.cpp'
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
