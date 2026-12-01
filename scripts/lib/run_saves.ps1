# The approved Vault and Container Ride saves (#398): the ones in speedrun.com's
# Portal 2 resources, which verifiers accept (THIRD_PARTY_NOTICES.md, "Run
# saves"). They are never committed: this repository's prerelease `run-saves`
# holds a copy of each original download, since speedrun.com refuses scripts.
# This fetches each once into .tools/run_saves/, checks the pinned SHA-256,
# takes the one .sav out of the zip and copies it into a client folder as
# saves/p2sr_vault.sav and saves/p2sr_containerride.sav, with a note on where
# they come from. The client's save redirect loads them from there; the game's
# own SAVE folder is never touched. A package carries them, so an install
# from one never downloads. Dot-source it:
# . (Join-Path $PSScriptRoot 'lib/run_saves.ps1')
# Works in Windows PowerShell 5.1 and PowerShell 7.

$runSavesRepository = 'aIIison/client'
$runSavesRelease = 'run-saves'

# each save: the release asset and its SHA-256, and the original it copies. A
# changed asset is refused: check the new one, then pin its hash here.
$runSaves = @(
    @{
        Name     = 'p2sr_vault'
        Title    = 'Vault Save'
        Author   = 'Mlugg'
        Original = 'https://www.speedrun.com/portal_2/resources, "Vault Save" (vault_save_47a447f3.zip)'
        Asset    = 'vault_save.zip'
        Hash     = '923CBE217807A95368CDB514AF94799D2329DA1087A62AD73A470505B44B45A0'
    },
    @{
        Name     = 'p2sr_containerride'
        Title    = 'Container Ride Save'
        Author   = 'Canteven'
        Original = 'https://www.speedrun.com/portal_2/resources, "Container Ride Save" (https://bit.ly/2CSJgWf)'
        Asset    = 'containerride_save.zip'
        Hash     = '45ACA1E3A8433F5C96103FEC1CB15D37A7B9F8200C05D066C3F4D38AF7C10FCF'
    }
)

# downloads one asset of the release into $Folder. The repository is
# private: gh when it is there, else the API with $env:GITHUB_TOKEN (the
# release workflow passes its own).
function Get-RunSaveAsset([string]$Asset, [string]$Folder) {
    if (Get-Command gh -ErrorAction SilentlyContinue) {
        & gh release download $runSavesRelease -R $runSavesRepository -p $Asset -D $Folder --clobber
        if ($LASTEXITCODE -ne 0) { throw "gh couldn't download $Asset from the $runSavesRelease release" }
        return
    }
    if (-not $env:GITHUB_TOKEN) { throw "$Asset needs gh or GITHUB_TOKEN: the $runSavesRelease release is in a private repository" }

    [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
    $ProgressPreference = 'SilentlyContinue'
    $headers = @{ Authorization = "Bearer $env:GITHUB_TOKEN"; 'X-GitHub-Api-Version' = '2022-11-28' }
    $release = Invoke-RestMethod -Uri "https://api.github.com/repos/$runSavesRepository/releases/tags/$runSavesRelease" -Headers $headers -UseBasicParsing
    $entry = @($release.assets | Where-Object { $_.name -eq $Asset }) | Select-Object -First 1
    if (-not $entry) { throw "the $runSavesRelease release has no $Asset" }
    $headers.Accept = 'application/octet-stream'
    Invoke-WebRequest -Uri $entry.url -Headers $headers -OutFile (Join-Path $Folder $Asset) -UseBasicParsing
}

# the one .sav in a downloaded zip, extracted into $Folder.
function Get-RunSaveFile([string]$Download, [string]$Folder) {
    if (Test-Path -LiteralPath $Folder) { Remove-Item -LiteralPath $Folder -Recurse -Force }
    Expand-Archive -LiteralPath $Download -DestinationPath $Folder -Force
    $saves = @(Get-ChildItem -LiteralPath $Folder -Recurse -File -Filter '*.sav')
    if ($saves.Count -ne 1) { throw "$Download holds $($saves.Count) .sav files, not one" }
    $save = $saves[0].FullName
    $head = [IO.File]::ReadAllBytes($save)
    if ($head.Length -lt 4 -or [Text.Encoding]::ASCII.GetString($head, 0, 4) -ne 'JSAV') { throw "$save is not a Source save" }
    return $save
}

# copies both approved saves into $ClientFolder/saves/.
function Copy-BundledRunSaves {
    param(
        [Parameter(Mandatory)][string]$Repository,
        [Parameter(Mandatory)][string]$ClientFolder
    )
    $cache = Join-Path $Repository '.tools/run_saves'
    New-Item -ItemType Directory -Force $cache | Out-Null
    $target = Join-Path $ClientFolder 'saves'
    New-Item -ItemType Directory -Force $target | Out-Null

    $note = @('The approved run saves for P2SR Client, from speedrun.com''s Portal 2 resources.', '')
    foreach ($save in $runSaves) {
        $download = Join-Path $cache $save.Asset
        if (-not (Test-Path -LiteralPath $download) -or (Get-FileHash -LiteralPath $download -Algorithm SHA256).Hash -ne $save.Hash) {
            Write-Host "Downloading the $($save.Title) from the $runSavesRelease release..."
            Get-RunSaveAsset $save.Asset $cache
        }
        $actual = (Get-FileHash -LiteralPath $download -Algorithm SHA256).Hash
        if ($actual -ne $save.Hash) {
            Remove-Item -LiteralPath $download -Force
            throw "the $($save.Title) SHA-256 $actual does not match the pinned $($save.Hash): the file changed. Check the new one before pinning it."
        }

        $file = Get-RunSaveFile $download (Join-Path $cache $save.Name)
        Copy-Item -LiteralPath $file -Destination (Join-Path $target "$($save.Name).sav") -Force
        $note += "$($save.Name).sav: $($save.Title) by $($save.Author)", "  original: $($save.Original)", "  SHA-256 of $($save.Asset): $($save.Hash)", ''
        Write-Host "Added the $($save.Title) as saves/$($save.Name).sav"
    }
    Set-Content -LiteralPath (Join-Path $target 'README.txt') -Value $note -Encoding utf8
}
