param(
    [ValidateSet('Release','Debug')][string]$Configuration = 'Release',
    [string]$BuildDirectory = '',
    [string]$Output = ''
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
. (Join-Path $PSScriptRoot 'lib/dxvk.ps1')

$platform = if ($IsLinux) { 'linux-x86' } else { 'win32' }
$boot = if ($IsLinux) { 'p2sr' } else { 'p2sr.exe' }
$core = if ($IsLinux) { 'p2sr_core.so' } else { 'p2sr_core.dll' }

if (-not $BuildDirectory) {
    $preset = if ($IsLinux) { 'linux-x86' } else { 'vs2022-x86' }
    $BuildDirectory = Join-Path $repo "build/$preset/$Configuration"
}
foreach ($name in $boot, $core) {
    if (-not (Test-Path -LiteralPath (Join-Path $BuildDirectory $name))) {
        throw "$name was not found in $BuildDirectory; run scripts/build.ps1 first."
    }
}
if (-not $Output) { $Output = Join-Path $repo "out/p2sr-client-$platform.zip" }

# the zip is the whole client folder; it is extracted anywhere outside the
# game install, never into it.
$stage = Join-Path $repo '.tools/package-stage'
if (Test-Path -LiteralPath $stage) { Remove-Item -LiteralPath $stage -Recurse -Force }
New-Item -ItemType Directory -Force $stage | Out-Null
New-Item -ItemType Directory -Force (Split-Path $Output) | Out-Null

Copy-Item -LiteralPath (Join-Path $BuildDirectory $boot) -Destination $stage -Force
Copy-Item -LiteralPath (Join-Path $BuildDirectory $core) -Destination $stage -Force
# the UI, the base trigger sets and the first-party mods (#174) sit next to the core.
foreach ($folder in 'ui', 'triggers', 'mods') {
    $source = Join-Path $BuildDirectory $folder
    if (-not (Test-Path -LiteralPath $source)) { throw "$folder was not found in $BuildDirectory; run scripts/build.ps1 first." }
    Copy-Item -LiteralPath $source -Destination (Join-Path $stage $folder) -Recurse -Force
}
# the newer DXVK the Newer DXVK setting loads (#383).
Copy-BundledDxvk -Repository $repo -ClientFolder $stage
Copy-Item -LiteralPath (Join-Path $repo 'README.md') -Destination $stage -Force
Copy-Item -LiteralPath (Join-Path $repo 'THIRD_PARTY_NOTICES.md') -Destination $stage -Force
Copy-Item -LiteralPath (Join-Path $repo 'LICENSE') -Destination (Join-Path $stage 'LICENSE.txt') -Force
# the client's icon, for a desktop entry or shortcut (the .exe carries its own).
Copy-Item -LiteralPath (Join-Path $repo 'res/p2sr.png') -Destination $stage -Force

$stageItems = Get-ChildItem -LiteralPath $stage -Force | Select-Object -ExpandProperty FullName
Remove-Item -LiteralPath $Output -Force -ErrorAction SilentlyContinue
Compress-Archive -LiteralPath $stageItems -DestinationPath $Output -Force
$hash = (Get-FileHash -LiteralPath $Output -Algorithm SHA256).Hash.ToLowerInvariant()
"$hash  $(Split-Path -Leaf $Output)" | Set-Content -LiteralPath "$Output.sha256" -Encoding ascii
Write-Host "Packaged $Output"
$dxvkLayout = if ($IsLinux) { '' } else { ' dxvk/,' }
Write-Host "Layout: $boot, $core, ui/, triggers/, mods/,$dxvkLayout p2sr.png, README.md, LICENSE.txt, THIRD_PARTY_NOTICES.md"

# the mod SDK: sdk/, the MIT-licensed example mods and the mod docs, in the
# repository's layout so the examples' CMake finds sdk/ and the docs' links work.
# The same files on every OS, so either build's zip will do.
$sdkOutput = Join-Path (Split-Path $Output) 'p2sr-sdk.zip'
$sdkStage = Join-Path $repo '.tools/package-sdk'
if (Test-Path -LiteralPath $sdkStage) { Remove-Item -LiteralPath $sdkStage -Recurse -Force }
foreach ($item in 'sdk', 'examples/mods/hud_theme', 'examples/mods/hud_value', 'docs/modding.md', 'docs/licensing-mods.md') {
    $target = Join-Path $sdkStage $item
    New-Item -ItemType Directory -Force (Split-Path $target) | Out-Null
    Copy-Item -LiteralPath (Join-Path $repo $item) -Destination $target -Recurse -Force
}
$sdkItems = Get-ChildItem -LiteralPath $sdkStage -Force | Select-Object -ExpandProperty FullName
Remove-Item -LiteralPath $sdkOutput -Force -ErrorAction SilentlyContinue
Compress-Archive -LiteralPath $sdkItems -DestinationPath $sdkOutput -Force
$sdkHash = (Get-FileHash -LiteralPath $sdkOutput -Algorithm SHA256).Hash.ToLowerInvariant()
"$sdkHash  $(Split-Path -Leaf $sdkOutput)" | Set-Content -LiteralPath "$sdkOutput.sha256" -Encoding ascii
Write-Host "Packaged $sdkOutput"
Write-Host "Layout: sdk/, examples/mods/hud_theme/, examples/mods/hud_value/, docs/modding.md, docs/licensing-mods.md"
