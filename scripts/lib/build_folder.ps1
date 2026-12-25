# Where scripts/build.ps1 leaves this OS's release build: the boot binary, the
# core and the folders beside them. Dot-source it:
# . (Join-Path $repo 'scripts/lib/build_folder.ps1')
function Get-BuildFolder {
    $repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
    $preset = if ($IsLinux) { 'linux-x86' } else { 'vs2022-x86' }

    Join-Path $repo "build/$preset/Release"
}
