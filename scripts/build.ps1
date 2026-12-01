param(
    [ValidateSet('Release','Debug')][string]$Configuration = 'Release',
    [switch]$SkipTests
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot

# one preset pair per OS; both are 32-bit because Portal 2 is.
$configure = if ($IsLinux) { 'linux-x86' } else { 'vs2022-x86' }
$build = if ($IsLinux) { "linux-$($Configuration.ToLowerInvariant())" } else { $Configuration.ToLowerInvariant() }

Push-Location $repo
try {
    & cmake --preset $configure
    if ($LASTEXITCODE -ne 0) { throw 'CMake configure failed' }
    # --parallel also builds independent projects at once; MSBuild otherwise runs them in turn.
    # Ninja (Linux) stops at the first failed file unless told to keep going; a CI run should
    # list every error at once.
    $keepGoing = if ($IsLinux) { @('--', '-k', '0') } else { @() }
    & cmake --build --preset $build --parallel @keepGoing
    if ($LASTEXITCODE -ne 0) { throw 'Build failed' }
    if (-not $SkipTests) {
        & ctest --preset $build
        if ($LASTEXITCODE -ne 0) { throw 'Tests failed' }
    }
} finally {
    Pop-Location
}
