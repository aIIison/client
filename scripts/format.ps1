param(
    [switch]$Check
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot

$clangFormatCommand = Get-Command clang-format -ErrorAction SilentlyContinue
$clangFormatPath = if ($clangFormatCommand) { $clangFormatCommand.Source } else { $null }
if (-not $clangFormatPath -and -not $IsLinux) {
    $bundled = Get-ChildItem 'C:\Program Files\Microsoft Visual Studio\2022' `
        -Recurse -Filter clang-format.exe -ErrorAction SilentlyContinue |
        Where-Object { $_.FullName -match '\\Llvm\\bin\\clang-format\.exe$' } |
        Select-Object -First 1
    if ($bundled) { $clangFormatPath = $bundled.FullName }
}
if (-not $clangFormatPath) {
    throw 'clang-format was not found. Install LLVM or the Visual Studio C++ Clang tools.'
}

# third_party is vendored as-is and never formatted.
$roots = 'src', 'sdk', 'tests', 'tools', 'examples' |
    ForEach-Object { Join-Path $repo $_ } |
    Where-Object { Test-Path -LiteralPath $_ }
$files = Get-ChildItem $roots -Recurse -File |
    Where-Object { $_.Extension -in '.c', '.cpp', '.hpp', '.h' }
if (-not $files) { return }

if ($Check) {
    & $clangFormatPath --dry-run --Werror @($files.FullName)
} else {
    & $clangFormatPath -i @($files.FullName)
}
if ($LASTEXITCODE -ne 0) { throw 'clang-format failed' }
