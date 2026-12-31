# The pictures behind the menus (src/features/menus/game_pictures.h): the game's own, enlarged and graded by
# scripts/menu_pictures.py, 8 MB. They are never committed: this repository's prerelease `startup-film` holds them beside
# the film. This fetches them once into .tools/menu_pictures/, checks the pinned SHA-256 and puts them into a client
# folder's theme, as ui/theme/game/. A package carries them, so an install from one never downloads. Dot-source it:
# . (Join-Path $PSScriptRoot 'lib/menu_pictures.ps1')
# Works in Windows PowerShell 5.1 and PowerShell 7.

. (Join-Path $PSScriptRoot 'pinned_file.ps1')

$menuPicturesUri = 'https://github.com/aIIison/client/releases/download/startup-film/menu_pictures_2.zip'
$menuPicturesHash = 'bdbd9a767641d7c4d65bff437be2dad19875e4f558e9d95d842e678a2273bf5e'

# unpacks them into $ClientFolder/ui/theme/game/. a build's folder is one too, for ui_sandbox.
function Copy-BundledMenuPictures {
    param(
        [Parameter(Mandatory)][string]$Repository,
        [Parameter(Mandatory)][string]$ClientFolder
    )
    $archive = Join-Path $Repository '.tools/menu_pictures/menu_pictures.zip'
    Get-PinnedFile -Uri $menuPicturesUri -Path $archive -Hash $menuPicturesHash
    Expand-Archive -LiteralPath $archive -DestinationPath (Join-Path $ClientFolder 'ui/theme/game') -Force
    Write-Host 'Added the pictures behind the menus as ui/theme/game/'
}
