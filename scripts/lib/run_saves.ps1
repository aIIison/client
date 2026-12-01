# The approved Vault and Container Ride saves (#398): the ones in speedrun.com's
# Portal 2 resources, which verifiers accept. They are never committed: this
# downloads each once into .tools/run_saves/, checks the pinned SHA-256, takes
# the .sav out of an archive and copies it into a client folder as
# saves/p2sr_vault.sav and saves/p2sr_containerride.sav, with a note on where
# they come from. The client's save redirect loads them from there; the game's
# own SAVE folder is never touched. Dot-source it:
# . (Join-Path $PSScriptRoot 'lib/run_saves.ps1')
# Works in Windows PowerShell 5.1 and PowerShell 7.

# speedrun.com's resource, where it downloads from and the SHA-256 of that
# download (THIRD_PARTY_NOTICES.md, "Run saves"). A changed file is refused:
# check the new one, then pin its hash here.
$runSaves = @(
    @{
        Name     = 'p2sr_vault'
        Title    = 'Vault Save'
        Author   = 'Mlugg'
        Resource = 'https://www.speedrun.com/portal_2/resources (Vault Save, resource azdcg)'
        Uri      = 'https://www.speedrun.com/static/resource/azdcg.zip?v=a398542'
        File     = 'vault_save_47a447f3.zip'
        Hash     = ''
    },
    @{
        Name     = 'p2sr_containerride'
        Title    = 'Container Ride Save'
        Author   = 'Canteven'
        # the resource links https://bit.ly/2CSJgWf, a Google Drive file;
        # Drive's direct download with confirm=t skips its scan notice.
        Resource = 'https://www.speedrun.com/portal_2/resources (Container Ride Save, resource kmkjv)'
        Uri      = 'https://drive.usercontent.google.com/download?id=1ZwhBdnYNeFi2pVEvhlAq_EU1OD1WFS8k&export=download&confirm=t'
        File     = 'container_ride_save.download'
        Hash     = ''
    }
)

# the save in a download: the file itself, or the one .sav in a zip.
function Get-RunSaveFile([string]$Download, [string]$Folder) {
    $bytes = [IO.File]::ReadAllBytes($Download)
    if ($bytes.Length -ge 4 -and [Text.Encoding]::ASCII.GetString($bytes, 0, 4) -eq 'JSAV') { return $Download }
    if ($bytes.Length -lt 2 -or $bytes[0] -ne 0x50 -or $bytes[1] -ne 0x4B) { throw "$Download is neither a save nor a zip" }

    if (Test-Path -LiteralPath $Folder) { Remove-Item -LiteralPath $Folder -Recurse -Force }
    # Expand-Archive only takes a .zip name.
    $zip = "$Folder.zip"
    Copy-Item -LiteralPath $Download -Destination $zip -Force
    Expand-Archive -LiteralPath $zip -DestinationPath $Folder -Force
    Remove-Item -LiteralPath $zip -Force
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
        $download = Join-Path $cache $save.File
        if (-not (Test-Path -LiteralPath $download) -or (Get-FileHash -LiteralPath $download -Algorithm SHA256).Hash -ne $save.Hash) {
            Write-Host "Downloading the $($save.Title) from $($save.Uri)..."
            # Windows PowerShell 5.1 may still default to TLS 1.0, which these hosts refuse.
            [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
            $ProgressPreference = 'SilentlyContinue'
            Invoke-WebRequest -Uri $save.Uri -OutFile $download -UseBasicParsing
        }
        $actual = (Get-FileHash -LiteralPath $download -Algorithm SHA256).Hash
        if ($actual -ne $save.Hash) {
            Remove-Item -LiteralPath $download -Force
            if (-not $save.Hash) { throw "no SHA-256 is pinned for the $($save.Title) yet; it downloaded as $actual. Check the file, then pin it in scripts/lib/run_saves.ps1." }
            throw "the $($save.Title) SHA-256 $actual does not match the pinned $($save.Hash): the source changed. Check the new file before pinning it."
        }

        $file = Get-RunSaveFile $download (Join-Path $cache $save.Name)
        Copy-Item -LiteralPath $file -Destination (Join-Path $target "$($save.Name).sav") -Force
        $note += "$($save.Name).sav: $($save.Title) by $($save.Author)", "  $($save.Resource)", "  downloaded from $($save.Uri), SHA-256 $($save.Hash)", ''
        Write-Host "Added the $($save.Title) as saves/$($save.Name).sav"
    }
    Set-Content -LiteralPath (Join-Path $target 'README.txt') -Value $note -Encoding utf8
}
