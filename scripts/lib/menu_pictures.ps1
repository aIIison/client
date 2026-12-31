# The pictures behind the menus (src/features/menus/game_pictures.h): the game's own, enlarged and graded by
# scripts/menu_pictures.py, 6 MB. They are never committed: this repository's prerelease `startup-film` holds them beside
# the film. This fetches them once into .tools/menu_pictures/, checks the pinned SHA-256 and puts them into a client
# folder's theme, as ui/theme/game/. A package carries them, so an install from one never downloads. Dot-source it:
# . (Join-Path $PSScriptRoot 'lib/menu_pictures.ps1')
# Works in Windows PowerShell 5.1 and PowerShell 7.

. (Join-Path $PSScriptRoot 'pinned_file.ps1')

$menuPicturesUri = 'https://github.com/aIIison/client/releases/download/startup-film/menu_pictures.zip'
$menuPicturesHash = '6c422d61868ee2cb84ffcb849e644926a703fc0339d64b1960ce14241d82ef86'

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
