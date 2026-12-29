#!/usr/bin/env pwsh
# Start with one server plugin in the game's temporary profile. Check both the client's report and whether
# the plugin ran. Windows ships a sample plugin. Linux builds a probe that leaves a marker when opened.
#   pwsh tests/game/plugin_block.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/game_process.ps1')

if (-not $Game) {
    try { $Game = Find-GameRoot } catch { Write-Host 'skipped: Portal 2 not found; pass -Game <folder>'; exit 2 }
}

if ($onWindows) {
    $file = (Join-Path $Game 'bin/serverplugin_empty').Replace('\', '/')
    if (-not (Test-Path -LiteralPath "$file.dll")) { Write-Host "skipped: the game has no $file.dll"; exit 2 }
} else {
    $compiler = Get-Command cc, clang, gcc -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
    if (-not $compiler) { Write-Host 'skipped: the Linux probe needs a C compiler with -m32'; exit 2 }
}

$folder = Join-Path ([IO.Path]::GetTempPath()) ("p2sr-test-plugins-" + [guid]::NewGuid().ToString('N').Substring(0, 8))
$profileFiles = Join-Path $folder 'profile'
$addons = Join-Path $profileFiles 'addons'
try {
    New-Item -ItemType Directory -Force -Path $addons | Out-Null
    if (-not $onWindows) {
        $source = Join-Path $folder 'plugin_probe_linux.c'
        Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'plugin_probe_linux.c') -Destination $source
        $file = Join-Path $folder 'p2sr_test_plugin'
        & $compiler.Source -m32 -shared -fPIC $source -o "$file.so"
        if ($LASTEXITCODE -ne 0) { throw 'could not build the 32-bit Linux plugin probe' }
    }

    # The engine loads "file" without its extension, as a plugin's own vdf names it.
    Set-Content -LiteralPath (
        Join-Path $addons 'p2sr_test_plugin.vdf'
    ) -Value "`"Plugin`"`r`n{`r`n`t`"file`" `"$file`"`r`n}`r`n" -Encoding ascii

    $arguments = @{
        Script = (Join-Path $PSScriptRoot 'plugin_block.cfg')
        DataFolder = (Join-Path $folder 'data')
        ProfileFiles = $profileFiles
        Game = $Game
    }
    if ($Build) { $arguments.Build = $Build }
    & (Join-Path $repo 'scripts/game_test.ps1') @arguments | Out-Null
    if ($LASTEXITCODE -eq 2) { exit 2 }
    $passed = $LASTEXITCODE -eq 0

    $console = Join-Path $folder 'data/logs/console.log'
    $lines = if (Test-Path -LiteralPath $console) { @(Get-Content -LiteralPath $console) } else { @() }
    $lines | Where-Object { $_ -match 'server plugin|empty_version|Emtpy-Plugin|Unverified plugins' } |
        ForEach-Object { Write-Host $_ }

    $name = [IO.Path]::GetFileName($file)
    $checks = [ordered]@{
        'the game test passed' = $passed
        'the client reported the plugin' = [bool]($lines -match "\[p2sr\] server plugin .*$name wasn't loaded")
        'p2sr_status lists it as blocked' = [bool]($lines -match "server plugins: blocked 1: $name \(")
        'no plugin reason on the run badge' = -not ($lines -match 'Unverified plugins loaded')
    }
    if ($onWindows) {
        $checks['the sample command is unknown'] = [bool]($lines -match 'Unknown command "empty_version"')
        $checks['the sample never ran'] = -not ($lines -match 'Emtpy-Plugin')
    } else {
        $checks['the probe was never opened'] = -not (Test-Path -LiteralPath "$source.loaded")
    }

    foreach ($check in $checks.GetEnumerator()) {
        Write-Host "$(if ($check.Value) { 'ok  ' } else { 'FAIL' }) $($check.Key)"
    }
    if ($checks.Values -contains $false) { exit 1 }
    Write-Host 'PASS'
} finally {
    Remove-Item -LiteralPath $folder -Recurse -Force -ErrorAction Continue
}
