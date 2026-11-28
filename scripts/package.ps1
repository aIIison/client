param(
    [ValidateSet('Release','Debug')][string]$Configuration = 'Release',
    [string]$BuildDirectory = '',
    [string]$Output = ''
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot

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
# the UI and the base trigger sets sit next to the core.
foreach ($folder in 'ui', 'triggers') {
    $source = Join-Path $BuildDirectory $folder
    if (-not (Test-Path -LiteralPath $source)) { throw "$folder was not found in $BuildDirectory; run scripts/build.ps1 first." }
    Copy-Item -LiteralPath $source -Destination (Join-Path $stage $folder) -Recurse -Force
}
Copy-Item -LiteralPath (Join-Path $repo 'README.md') -Destination $stage -Force
Copy-Item -LiteralPath (Join-Path $repo 'THIRD_PARTY_NOTICES.md') -Destination $stage -Force
Copy-Item -LiteralPath (Join-Path $repo 'LICENSE') -Destination (Join-Path $stage 'LICENSE.txt') -Force

$stageItems = Get-ChildItem -LiteralPath $stage -Force | Select-Object -ExpandProperty FullName
Remove-Item -LiteralPath $Output -Force -ErrorAction SilentlyContinue
Compress-Archive -LiteralPath $stageItems -DestinationPath $Output -Force
$hash = (Get-FileHash -LiteralPath $Output -Algorithm SHA256).Hash.ToLowerInvariant()
"$hash  $(Split-Path -Leaf $Output)" | Set-Content -LiteralPath "$Output.sha256" -Encoding ascii
Write-Host "Packaged $Output"
Write-Host "Layout: $boot, $core, ui/, triggers/, README.md, LICENSE.txt, THIRD_PARTY_NOTICES.md"
