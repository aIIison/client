# The newer DXVK the client offers (newer_dxvk, #383): p2boost's tested build,
# the official DXVK release's 32-bit d3d9.dll. It is never committed: this
# downloads the pinned release once into .tools/dxvk/, checks both hashes and
# copies the DLL into a client folder as dxvk/dxvk_d3d9.dll, with DXVK's
# license. The core loads it from there; the game's own bin/dxvk_d3d9.dll is
# never touched. Dot-source it: . (Join-Path $PSScriptRoot 'lib/dxvk.ps1')
# Works in Windows PowerShell 5.1 and PowerShell 7.

# the release p2boost measured and accepts (THIRD_PARTY_NOTICES.md).
$dxvkVersion = '3.0.2'
$dxvkArchiveUri = "https://github.com/doitsujin/dxvk/releases/download/v$dxvkVersion/dxvk-$dxvkVersion.tar.gz"
$dxvkArchiveHash = '9C538924110A7CDEF871CA36DEE218C0774124374FFDEB38AF4B76BE55BDF7C2'
$dxvkDllHash = '44A2E749694128710CCE3A545C954BD9D986DD6A8EA61BB08D931C2EF0190488'

# copies the bundled DXVK into $ClientFolder/dxvk/. Windows only for now: the
# Linux client needs a DXVK-native build (#389).
function Copy-BundledDxvk {
    param(
        [Parameter(Mandatory)][string]$Repository,
        [Parameter(Mandatory)][string]$ClientFolder
    )
    if ($IsLinux) {
        Write-Host 'The newer DXVK is Windows-only for now; the Linux client keeps the game''s own.'
        return
    }

    $cache = Join-Path $Repository '.tools/dxvk'
    New-Item -ItemType Directory -Force $cache | Out-Null
    $archive = Join-Path $cache "dxvk-$dxvkVersion.tar.gz"
    if (-not (Test-Path -LiteralPath $archive) -or (Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash -ne $dxvkArchiveHash) {
        Write-Host "Downloading DXVK $dxvkVersion from GitHub..."
        # Windows PowerShell 5.1 may still default to TLS 1.0, which GitHub refuses.
        [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
        $ProgressPreference = 'SilentlyContinue'
        Invoke-WebRequest -Uri $dxvkArchiveUri -OutFile $archive -UseBasicParsing
    }
    $actual = (Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash
    if ($actual -ne $dxvkArchiveHash) {
        Remove-Item -LiteralPath $archive -Force
        throw "dxvk-$dxvkVersion.tar.gz SHA-256 $actual does not match the pinned $dxvkArchiveHash"
    }

    # only the one file we ship comes out of the archive. relative paths,
    # because GNU tar (Git's, when it comes first in PATH) reads "E:" as a host.
    $member = "dxvk-$dxvkVersion/x32/d3d9.dll"
    Push-Location -LiteralPath $cache
    try {
        & tar -xzf (Split-Path -Leaf $archive) $member
        if ($LASTEXITCODE -ne 0) { throw "tar couldn't extract $member from $archive" }
    } finally {
        Pop-Location
    }
    $source = Join-Path $cache $member
    $actual = (Get-FileHash -LiteralPath $source -Algorithm SHA256).Hash
    if ($actual -ne $dxvkDllHash) { throw "$member SHA-256 $actual does not match p2boost's tested $dxvkDllHash" }

    $target = Join-Path $ClientFolder 'dxvk'
    New-Item -ItemType Directory -Force $target | Out-Null
    Copy-Item -LiteralPath $source -Destination (Join-Path $target 'dxvk_d3d9.dll') -Force
    # the release archive has no license text; it is DXVK's zlib license from
    # the same tag, vendored with the DXVK-native headers.
    Copy-Item -LiteralPath (Join-Path $Repository 'third_party/dxvk_native_headers/LICENSE') -Destination (Join-Path $target 'LICENSE.txt') -Force
    Write-Host "Added DXVK $dxvkVersion (x86) as dxvk/dxvk_d3d9.dll"
}
