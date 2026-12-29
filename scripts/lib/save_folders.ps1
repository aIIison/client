# The save folders of a game test that makes a run save: the build's own,
# where the save redirect keeps it (#393), and the game's, which it must never
# reach. Dot-source it: . (Join-Path $repo 'scripts/lib/save_folders.ps1')
# Works in Windows PowerShell 5.1 and PowerShell 7.

# a saves folder in the client's folder for a test's own Vault save. only a
# package has one, with the approved saves, which a test must not write over.
# Remove-BuildSaves takes out what the test made.
function New-BuildSaves([string]$Build) {
    $saves = Join-Path $Build 'saves'
    if (Test-Path -LiteralPath (Join-Path $saves 'p2sr_vault.sav')) {
        throw "$saves has a Vault save already: use a build without one"
    }
    New-Item -ItemType Directory -Force -Path $saves | Out-Null
    $saves
}

function Remove-BuildSaves([string]$Saves) {
    Get-ChildItem -LiteralPath $Saves -Filter 'p2sr_vault*' | Remove-Item -Force
    if (-not (Get-ChildItem -LiteralPath $Saves -Force)) { Remove-Item -LiteralPath $Saves -Force }
}

# the install's save folder as every file's name, size and time: only listed,
# never opened, so the player's saves are neither read nor changed.
function Get-InstallSaveListing([string]$Game) {
    $saves = Join-Path $Game 'portal2/SAVE'
    if (-not (Test-Path -LiteralPath $saves)) { return '' }
    (Get-ChildItem -LiteralPath $saves -Recurse -File | Sort-Object FullName |
        ForEach-Object { $_.FullName + ':' + $_.Length + ':' + $_.LastWriteTimeUtc.Ticks }) -join ';'
}

# the test profile's save folder exists only while the game runs (the
# launcher deletes the profile afterwards): a background job notes every
# file name that appears in the SAVE folder of a profile made from now on.
# Stop-ProfileSaveWatcher ends it and returns the names.
function Start-ProfileSaveWatcher {
    $started = Get-Date
    $profiles = Join-Path ([IO.Path]::GetTempPath()) 'p2sr-test'
    $seenFile = Join-Path ([IO.Path]::GetTempPath()) ("p2sr-saves-seen-" + [guid]::NewGuid().ToString('N') + '.txt')
    $job = Start-Job -ArgumentList $profiles, $started, $seenFile -ScriptBlock {
        param($profiles, $started, $seenFile)
        $seen = @{}
        while ($true) {
            if (Test-Path -LiteralPath $profiles) {
                Get-ChildItem -LiteralPath $profiles -Directory -Filter 'game-test-*' -ErrorAction SilentlyContinue |
                    Where-Object { $_.CreationTime -ge $started } | ForEach-Object {
                        $save = Join-Path $_.FullName 'portal2/SAVE'
                        if (Test-Path -LiteralPath $save) {
                            Get-ChildItem -LiteralPath $save -Recurse -File -ErrorAction SilentlyContinue | ForEach-Object {
                                if (-not $seen.ContainsKey($_.Name)) { $seen[$_.Name] = $true; Add-Content -LiteralPath $seenFile -Value $_.Name }
                            }
                        }
                    }
            }
            Start-Sleep -Milliseconds 200
        }
    }
    @{ Job = $job; File = $seenFile }
}

function Stop-ProfileSaveWatcher($Watcher) {
    Stop-Job $Watcher.Job
    Remove-Job $Watcher.Job -Force
    $names = @()
    if (Test-Path -LiteralPath $Watcher.File) {
        $names = @(Get-Content -LiteralPath $Watcher.File)
        Remove-Item -LiteralPath $Watcher.File -Force
    }
    , $names
}
