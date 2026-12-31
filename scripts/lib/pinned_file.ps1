# A file from the internet that has to be exactly the one it was when it was pinned here. Dot-source it:
# . (Join-Path $PSScriptRoot 'pinned_file.ps1')
# Works in Windows PowerShell 5.1 and PowerShell 7.

# downloads $Uri to $Path, unless the right file is there already. one with another SHA-256 is deleted and refused.
function Get-PinnedFile {
    param(
        [Parameter(Mandatory)][string]$Uri,
        [Parameter(Mandatory)][string]$Path,
        [Parameter(Mandatory)][string]$Hash
    )
    $name = Split-Path -Leaf $Path
    if ((Test-Path -LiteralPath $Path) -and (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash -eq $Hash) { return }

    Write-Host "Downloading $name..."
    New-Item -ItemType Directory -Force (Split-Path -Parent $Path) | Out-Null
    # Windows PowerShell 5.1 may still default to TLS 1.0, which GitHub refuses.
    [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
    $ProgressPreference = 'SilentlyContinue'
    Invoke-WebRequest -Uri $Uri -OutFile $Path -UseBasicParsing

    $actual = (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash
    if ($actual -ne $Hash) {
        Remove-Item -LiteralPath $Path -Force
        throw "$name has the SHA-256 $actual, not the pinned $Hash. If the file changed on purpose, check the new one before pinning it."
    }
}
