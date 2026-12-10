param(
    # the portal2-mtriggers commit the client ships; bump it to take upstream fixes.
    [string]$Commit = 'a3c59926a35e083271286e23db6c06e631f98f05',
    [string]$Checkout = '',
    [ValidateSet('Release','Debug')][string]$Configuration = 'Release',
    [string]$BuildDirectory = ''
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot

# regenerates src/features/triggers/base/ from p2sr/portal2-mtriggers at the
# pinned commit with the client's own importer (tools/triggers_import), so the
# shipped files are exactly what import_sar makes of upstream. the checkout is
# the ignored .tools/portal2-mtriggers the full-set test also reads.
if (-not $Checkout) { $Checkout = Join-Path $repo '.tools/portal2-mtriggers' }
if (-not (Test-Path -LiteralPath $Checkout)) {
    & git clone --quiet https://github.com/p2sr/portal2-mtriggers $Checkout
    if ($LASTEXITCODE -ne 0) { throw 'git clone failed' }
}
& git -C $Checkout cat-file -e "$Commit^{commit}" 2>$null
if ($LASTEXITCODE -ne 0) {
    & git -C $Checkout fetch --quiet origin
    if ($LASTEXITCODE -ne 0) { throw 'git fetch failed' }
}
& git -C $Checkout checkout --quiet --detach $Commit
if ($LASTEXITCODE -ne 0) { throw "commit $Commit is not in $Checkout" }

if (-not $BuildDirectory) {
    $preset = if ($IsLinux) { 'linux-x86' } else { 'vs2022-x86' }
    $BuildDirectory = Join-Path $repo "build/$preset/$Configuration"
}
$tool = Join-Path $BuildDirectory $(if ($IsLinux) { 'triggers_import' } else { 'triggers_import.exe' })
if (-not (Test-Path -LiteralPath $tool)) { throw "triggers_import was not found in $BuildDirectory; run scripts/build.ps1 first." }

# the committer date orders commits, so an older shipped set never replaces a newer online update.
$committedAt = (& git -C $Checkout show -s --format=%ct $Commit).Trim()
if ($LASTEXITCODE -ne 0) { throw "can't read the date of $Commit" }

# a set upstream removed must not linger, so the folder starts empty.
$out = Join-Path $repo 'src/features/triggers/base'
# the recorded partner's per-map gate lists (<map>.gates.json, #966) live there too and stay.
if (Test-Path -LiteralPath $out) { Get-ChildItem -LiteralPath $out -Filter '*.json' | Where-Object { $_.Name -notlike '*.gates.json' } | Remove-Item -Force }
New-Item -ItemType Directory -Force $out | Out-Null
& $tool $Checkout $Commit $committedAt $out
if ($LASTEXITCODE -ne 0) { throw 'triggers_import failed' }
Write-Host "Wrote $out from p2sr/portal2-mtriggers at $Commit; update THIRD_PARTY_NOTICES.md when the commit changes."
