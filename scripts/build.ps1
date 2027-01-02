param(
    [ValidateSet('Release','Debug')][string]$Configuration = 'Release',
    [switch]$SkipTests,
    # the core as players get it, without the in-game test mode (docs/testing.md). Any other build has it.
    [switch]$Player
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot

# one preset pair per OS; both are 32-bit because Portal 2 is, and both build with Ninja.
$configure = if ($IsLinux) { 'linux-x86' } else { 'vs2022-x86' }
$build = if ($IsLinux) { "linux-$($Configuration.ToLowerInvariant())" } else { $Configuration.ToLowerInvariant() }

# Windows: Ninja runs Visual Studio 2022's x86 compiler, so the build needs its x86 developer
# environment (cl, link, rc on PATH). A shell that already has it keeps it; any other gets it from
# vcvarsall, the way the developer command prompt does.
if (-not $IsLinux -and $env:VSCMD_ARG_TGT_ARCH -ne 'x86') {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
    $vs = if (Test-Path -LiteralPath $vswhere) {
        & $vswhere -version '[17.0,18.0)' -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    }
    if (-not $vs) { throw 'Visual Studio 2022 with the Desktop C++ workload was not found' }

    # run vcvarsall and take over the variables it sets.
    $vcvars = Join-Path $vs 'VC/Auxiliary/Build/vcvarsall.bat'
    $environment = & cmd.exe /d /c "`"$vcvars`" x86 >nul && set"
    if ($LASTEXITCODE -ne 0) { throw "$vcvars x86 failed" }
    foreach ($line in $environment) {
        $name, $value = $line -split '=', 2
        if ($value -ne $null) { Set-Item -LiteralPath "env:$name" -Value $value }
    }
}

# a build folder made by the Visual Studio generator (before #1156) is configured again for Ninja;
# its old project files are left alone and the binaries are rebuilt in place.
$cache = Join-Path $repo "build/$configure/CMakeCache.txt"
if ((Test-Path -LiteralPath $cache) -and (Select-String -LiteralPath $cache -Pattern '^CMAKE_GENERATOR:INTERNAL=Visual Studio' -Quiet)) {
    Remove-Item -LiteralPath $cache
    Remove-Item -LiteralPath (Join-Path $repo "build/$configure/CMakeFiles") -Recurse -Force
}

# configure, build, then test.
Push-Location $repo
try {
    # said each time, or CMake would keep the last build's answer.
    & cmake --preset $configure "-DP2SR_IN_GAME_TESTS=$(if ($Player) { 'OFF' } else { 'ON' })"
    if ($LASTEXITCODE -ne 0) { throw 'CMake configure failed' }
    # Ninja stops at the first failed file unless told to keep going; a CI run should list every
    # error at once.
    & cmake --build --preset $build -- -k 0
    if ($LASTEXITCODE -ne 0) { throw 'Build failed' }
    if (-not $SkipTests) {
        & ctest --preset $build
        if ($LASTEXITCODE -ne 0) { throw 'Tests failed' }
    }
} finally {
    Pop-Location
}
