# The newer DXVK the client offers (newer_dxvk, #383): p2boost's tested build,
# the official DXVK release's 32-bit d3d9.dll on Windows, and on Linux (#389)
# the same release's 32-bit DXVK-native libdxvk_d3d9.so. It is never
# committed: this downloads the pinned release once into .tools/dxvk/, checks
# both hashes and copies the library into a client folder as
# dxvk/dxvk_d3d9.dll or dxvk/libdxvk_d3d9.so, with DXVK's license. The core
# loads it from there; the game's own DXVK is never touched. Dot-source it:
# . (Join-Path $PSScriptRoot 'lib/dxvk.ps1')
# Works in Windows PowerShell 5.1 and PowerShell 7.

# the release p2boost measured and accepts (THIRD_PARTY_NOTICES.md).
$dxvkVersion = '3.0.2'
$dxvkArchiveUri = "https://github.com/doitsujin/dxvk/releases/download/v$dxvkVersion/dxvk-$dxvkVersion.tar.gz"
$dxvkArchiveHash = '9C538924110A7CDEF871CA36DEE218C0774124374FFDEB38AF4B76BE55BDF7C2'
$dxvkDllHash = '44A2E749694128710CCE3A545C954BD9D986DD6A8EA61BB08D931C2EF0190488'
# the DXVK-native build of the same release (Steam Runtime sniper) and its
# 32-bit libdxvk_d3d9.so, as GitHub publishes them (the release's asset digest).
$dxvkNativeArchiveUri = "https://github.com/doitsujin/dxvk/releases/download/v$dxvkVersion/dxvk-native-$dxvkVersion-steamrt-sniper.tar.gz"
$dxvkNativeArchiveHash = '4A11CCF93B2D325F44D710AE86EB630721D3C232A3C333E76581ADC4913112D3'
$dxvkNativeLibraryHash = '1D6E2AD75E8AF66A4292D04555E9DBA8AE3BC3B50B78F564C1FF42B617E0AB8D'

# downloads one pinned archive into $Cache once, checks its hash and extracts
# one member; the member's path comes back.
function Get-DxvkMember([string]$Cache, [string]$Uri, [string]$ArchiveHash, [string]$Member) {
    $archive = Join-Path $Cache (Split-Path -Leaf $Uri)
    if (-not (Test-Path -LiteralPath $archive) -or (Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash -ne $ArchiveHash) {
        Write-Host "Downloading $(Split-Path -Leaf $Uri) from GitHub..."
        # Windows PowerShell 5.1 may still default to TLS 1.0, which GitHub refuses.
        [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
        $ProgressPreference = 'SilentlyContinue'
        Invoke-WebRequest -Uri $Uri -OutFile $archive -UseBasicParsing
    }
    $actual = (Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash
    if ($actual -ne $ArchiveHash) {
        Remove-Item -LiteralPath $archive -Force
        throw "$(Split-Path -Leaf $archive) SHA-256 $actual does not match the pinned $ArchiveHash"
    }

    # relative paths, because GNU tar (Git's, when it comes first in PATH)
    # reads "E:" as a host.
    Push-Location -LiteralPath $Cache
    try {
        & tar -xzf (Split-Path -Leaf $archive) $Member
        if ($LASTEXITCODE -ne 0) { throw "tar couldn't extract $Member from $archive" }
    } finally {
        Pop-Location
    }
    return (Join-Path $Cache $Member)
}

# the game's shaderapivk.so needs libdxvk_d3d9.so, and the dynamic loader hands
# that name an object already loaded only when its SONAME is the same; the
# release's says libdxvk_d3d9.so.0. The name is rewritten in place in the
# dynamic string table (the new one is shorter, padded with NULs), so nothing
# else moves. docs/re/renderer.md, "The bundled DXVK-native".
function Set-DxvkSoname([string]$Path) {
    $bytes = [IO.File]::ReadAllBytes($Path)
    $old = [Text.Encoding]::ASCII.GetBytes("`0libdxvk_d3d9.so.0`0")
    $at = -1
    for ($index = 0; $index -le $bytes.Length - $old.Length; ++$index) {
        $same = $true
        for ($offset = 0; $offset -lt $old.Length -and $same; ++$offset) { $same = $bytes[$index + $offset] -eq $old[$offset] }
        if ($same) {
            if ($at -ge 0) { throw "libdxvk_d3d9.so.0 is in $Path more than once" }
            $at = $index
        }
    }
    if ($at -lt 0) { throw "libdxvk_d3d9.so.0 isn't in $Path" }
    $new = [Text.Encoding]::ASCII.GetBytes("`0libdxvk_d3d9.so`0`0`0")
    [Array]::Copy($new, 0, $bytes, $at, $new.Length)
    [IO.File]::WriteAllBytes($Path, $bytes)
}

# copies the bundled DXVK into $ClientFolder/dxvk/: the release's 32-bit
# d3d9.dll on Windows, its 32-bit DXVK-native libdxvk_d3d9.so on Linux.
# $Linux picks the Linux library on any host, for a Linux package built
# elsewhere.
function Copy-BundledDxvk {
    param(
        [Parameter(Mandatory)][string]$Repository,
        [Parameter(Mandatory)][string]$ClientFolder,
        [switch]$Linux
    )
    $forLinux = $Linux -or $IsLinux
    $cache = Join-Path $Repository '.tools/dxvk'
    New-Item -ItemType Directory -Force $cache | Out-Null
    $target = Join-Path $ClientFolder 'dxvk'
    New-Item -ItemType Directory -Force $target | Out-Null

    if ($forLinux) {
        # only the one file we ship comes out of the archive; the .so and .so.0
        # beside it are links to it.
        $member = 'usr/lib32/libdxvk_d3d9.so.0.30002'
        $source = Get-DxvkMember $cache $dxvkNativeArchiveUri $dxvkNativeArchiveHash $member
        $actual = (Get-FileHash -LiteralPath $source -Algorithm SHA256).Hash
        if ($actual -ne $dxvkNativeLibraryHash) { throw "$member SHA-256 $actual does not match the pinned $dxvkNativeLibraryHash" }
        $library = Join-Path $target 'libdxvk_d3d9.so'
        Copy-Item -LiteralPath $source -Destination $library -Force
        Set-DxvkSoname $library
        Copy-Item -LiteralPath (Join-Path $Repository 'third_party/dxvk_native_headers/LICENSE') -Destination (Join-Path $target 'LICENSE.txt') -Force
        Write-Host "Added DXVK-native $dxvkVersion (x86) as dxvk/libdxvk_d3d9.so, its SONAME set to libdxvk_d3d9.so"
        return
    }

    # only the one file we ship comes out of the archive.
    $member = "dxvk-$dxvkVersion/x32/d3d9.dll"
    $source = Get-DxvkMember $cache $dxvkArchiveUri $dxvkArchiveHash $member
    $actual = (Get-FileHash -LiteralPath $source -Algorithm SHA256).Hash
    if ($actual -ne $dxvkDllHash) { throw "$member SHA-256 $actual does not match p2boost's tested $dxvkDllHash" }

    Copy-Item -LiteralPath $source -Destination (Join-Path $target 'dxvk_d3d9.dll') -Force
    # the release archive has no license text; it is DXVK's zlib license from
    # the same tag, vendored with the DXVK-native headers.
    Copy-Item -LiteralPath (Join-Path $Repository 'third_party/dxvk_native_headers/LICENSE') -Destination (Join-Path $target 'LICENSE.txt') -Force
    Write-Host "Added DXVK $dxvkVersion (x86) as dxvk/dxvk_d3d9.dll"
}
