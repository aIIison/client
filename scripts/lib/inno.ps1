# The compiler of the Windows setup (scripts/setup.iss, #1986): Inno Setup. It
# is never committed: this downloads the pinned release once into .tools/inno/,
# checks its hash and unpacks it there as a portable copy, which adds nothing to
# Windows. Dot-source it: . (Join-Path $PSScriptRoot 'lib/inno.ps1')
# Works in Windows PowerShell 5.1 and PowerShell 7.
$innoVersion = '7.1.1'
$innoUri = "https://github.com/jrsoftware/issrc/releases/download/is-$($innoVersion -replace '\.', '_')/innosetup-$innoVersion-x64.exe"
$innoHash = '8A5A6711C3766A6E5FB74F280BA0E3551E719CE94538D901FDBD1F8F9920B3F0'

# the path of ISCC.exe, Inno Setup's command line compiler.
function Get-InnoCompiler([string]$Repository) {
    $folder = Join-Path $Repository ".tools/inno/$innoVersion"
    $compiler = Join-Path $folder 'ISCC.exe'
    if (Test-Path -LiteralPath $compiler) { return $compiler }

    New-Item -ItemType Directory -Force (Split-Path -Parent $folder) | Out-Null
    $download = "$folder.exe"
    Write-Host "Downloading $(Split-Path -Leaf $innoUri) from GitHub..."
    # Windows PowerShell 5.1 may still default to TLS 1.0, which GitHub refuses.
    [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
    $ProgressPreference = 'SilentlyContinue'
    Invoke-WebRequest -Uri $innoUri -OutFile $download -UseBasicParsing

    $actual = (Get-FileHash -LiteralPath $download -Algorithm SHA256).Hash
    if ($actual -ne $innoHash) {
        Remove-Item -LiteralPath $download -Force
        throw "Inno Setup's SHA-256 $actual does not match the pinned $innoHash"
    }

    $arguments = '/PORTABLE=1', '/CURRENTUSER', '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', "/DIR=`"$folder`""
    $process = Start-Process -FilePath $download -ArgumentList $arguments -PassThru -Wait
    Remove-Item -LiteralPath $download -Force
    if (-not (Test-Path -LiteralPath $compiler)) { throw "Inno Setup couldn't be unpacked (exit code $($process.ExitCode))" }
    return $compiler
}

# makes the setup at $Path from a client folder. scripts/setup.iss says what $AppName is for.
function New-Setup([string]$Repository, [string]$Stage, [string]$Version, [string]$Path, [string]$AppName = 'P2SR Client') {
    $compiler = Get-InnoCompiler $Repository
    $arguments = @(
        '--quiet'
        "--define=AppName=$AppName"
        "--define=Version=$Version"
        "--define=Stage=$Stage"
        "--define=Output=$(Split-Path -Parent $Path)"
        "--define=OutputName=$([IO.Path]::GetFileNameWithoutExtension($Path))"
        (Join-Path $Repository 'scripts/setup.iss')
    )
    & $compiler @arguments
    if ($LASTEXITCODE -ne 0) { throw "Inno Setup couldn't make $Path" }
}
