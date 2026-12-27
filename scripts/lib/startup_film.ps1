# The startup film (src/splash/): its pictures and its sound, 45 to 55 MB, are never committed. This repository's
# prerelease `startup-film` holds the finished film: film.mp4 (H.264) for Windows and the same in film.webm (VP9) for
# Linux, whose systems have no H.264 decoder for a 32-bit program. This fetches each file once into
# .tools/startup_film/, checks its pinned SHA-256 and copies it into a client folder as splash/. A package carries them,
# so an install from one never downloads. Dot-source it:
# . (Join-Path $PSScriptRoot 'lib/startup_film.ps1')
# Works in Windows PowerShell 5.1 and PowerShell 7.

$startupFilmUri = 'https://github.com/aIIison/client/releases/download/startup-film'

# a changed file is refused: src/splash/film.h has to fit the film, so both change together.
$startupFilmPictures = if ($IsLinux) {
    @{ Name = 'film.webm'; Hash = '1da3b7a7738a59c83d74762aebe5c57de5f268780ee34dd50e1acbb771308f84' }
} else {
    @{ Name = 'film.mp4'; Hash = 'c2b4ffcb6a25ccf26ecf51725023d1165d8eb5966447f4a0d217d19e1099b3b6' }
}
$startupFilmFiles = @($startupFilmPictures, @{ Name = 'sound.flac'; Hash = '1fb2283003dc4135e4519053bb992991896e5e8a5727bece05d6218c21d37132' })

# copies the film into $ClientFolder/splash/.
function Copy-BundledStartupFilm {
    param(
        [Parameter(Mandatory)][string]$Repository,
        [Parameter(Mandatory)][string]$ClientFolder
    )
    [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
    $ProgressPreference = 'SilentlyContinue'
    $cache = Join-Path $Repository '.tools/startup_film'
    $target = Join-Path $ClientFolder 'splash'
    New-Item -ItemType Directory -Force $cache, $target | Out-Null

    foreach ($file in $startupFilmFiles) {
        $download = Join-Path $cache $file.Name
        if (-not (Test-Path -LiteralPath $download) -or (Get-FileHash -LiteralPath $download -Algorithm SHA256).Hash -ne $file.Hash) {
            Write-Host "Downloading the startup film's $($file.Name)..."
            Invoke-WebRequest -Uri "$startupFilmUri/$($file.Name)" -OutFile $download -UseBasicParsing
        }
        $actual = (Get-FileHash -LiteralPath $download -Algorithm SHA256).Hash
        if ($actual -ne $file.Hash) {
            Remove-Item -LiteralPath $download -Force
            throw "the startup film's $($file.Name) has the SHA-256 $actual, not the pinned $($file.Hash)"
        }
        Copy-Item -LiteralPath $download -Destination (Join-Path $target $file.Name) -Force
    }
    Write-Host 'Added the startup film as splash/'
}
