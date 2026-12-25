#!/usr/bin/env pwsh
# auto_update: the whole automatic update, hidden, against a fake release server
# on 127.0.0.1. Needs two release builds and openssl. Exit code 0 when every
# check holds, 2 when it cannot run.
#
#   $env:P2SR_VERSION = '0.1.1-rc.1'; pwsh -File scripts/build.ps1 -SkipTests
#   (copy the boot binary, the core, version.txt, ui, triggers and mods from the build to a folder)
#   $env:P2SR_VERSION = '0.1.0'; pwsh -File scripts/build.ps1 -SkipTests
#   pwsh -File tests/game/auto_update.ps1 -NewBuild <that folder>
param(
    [Parameter(Mandatory = $true)][string]$NewBuild,
    [string]$Build = '',
    [string]$Game = ''
)

# How it works:
# auto_update: the whole automatic update, hidden. A fake release server on
# 127.0.0.1 (honoured only in test mode, through update_check.test_url) offers a newer
# pre-release whose SHA256SUMS.txt is signed with a key made for this run (update_check.test_key);
# the package is -NewBuild's files, packed as package.ps1 does (a .zip on Windows, a .tar.gz
# that keeps the execute bits on Linux). Two game runs through
# scripts/game_test.ps1 -Installed, sharing one user data folder and one client folder, both in
# a temporary folder:
#   1. the installed client (-Build) downloads, checks and stages the update and says so;
#   2. its boot binary swaps the update in at the next start and starts the new one, which says
#      it was updated.
# On Windows the runs use a desktop of their own (game_test.ps1's default), which the new p2sr.exe the boot
# starts stays on; on Linux the boot execs the new p2sr in the same process. Linux also checks
# that the boot binary and install.sh keep their execute bit, and that the player's own files
# in the client folder (there also the user data folder) stay. Needs two release builds, the
# installed one older than the new one, and openssl (Git for Windows has it). Exit code 0 when
# every check holds, 2 when it can't run.

$ErrorActionPreference = 'Stop'

# Windows PowerShell 5.1 has no $IsWindows; it only runs on Windows.
$onWindows = ($PSVersionTable.PSEdition -eq 'Desktop') -or $IsWindows
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/build_folder.ps1')
. (Join-Path $repo 'scripts/lib/test_settings.ps1')
if (-not $Build) { $Build = Get-BuildFolder }

$boot = if ($onWindows) { 'p2sr.exe' } else { 'p2sr' }
$core = if ($onWindows) { 'p2sr_core.dll' } else { 'p2sr_core.so' }
$oldVersion = (Get-Content -LiteralPath (Join-Path $Build 'version.txt') -TotalCount 1).Trim()
$newVersion = (Get-Content -LiteralPath (Join-Path $NewBuild 'version.txt') -TotalCount 1).Trim()
if ($oldVersion -like '0.0.0*' -or $newVersion -like '0.0.0*' -or $oldVersion -eq $newVersion) {
    Write-Error "needs two release builds, the new one newer: -Build is $oldVersion, -NewBuild is $newVersion" -ErrorAction Continue
    exit 2
}

$openssl = (Get-Command openssl -ErrorAction SilentlyContinue | Select-Object -First 1 -ExpandProperty Source)
foreach ($candidate in 'C:\Program Files\Git\usr\bin\openssl.exe', 'C:\Program Files\Git\mingw64\bin\openssl.exe') {
    if (-not $openssl -and (Test-Path -LiteralPath $candidate)) { $openssl = $candidate }
}

if (-not $openssl) { Write-Error 'openssl not found; install Git for Windows (on Linux, openssl)' -ErrorAction Continue; exit 2 }

# Linux: whether a file has its execute bit.
function Test-Executable([string]$Path) {
    & test -x $Path
    return $LASTEXITCODE -eq 0
}

function ConvertTo-Hex([byte[]]$Bytes) { -join ($Bytes | ForEach-Object { $_.ToString('x2') }) }

$folder = Join-Path (
    [IO.Path]::GetTempPath()
) (
    'p2sr-test-autoupdate-' + [guid]::NewGuid().ToString('N').Substring(0, 8)
)
$files = Join-Path $folder 'release'
$keyFolder = Join-Path $folder 'key'
New-Item -ItemType Directory -Force -Path $files, $keyFolder | Out-Null

# the package: the new build's client files, packed as scripts/package.ps1 does.
$packageName = if ($onWindows) {
    "p2sr-client-$newVersion-win32.zip"
} else {
    "p2sr-client-$newVersion-linux-x86.tar.gz"
}

$stage = Join-Path $folder 'stage'
New-Item -ItemType Directory -Force -Path $stage | Out-Null
foreach ($name in $boot, $core, 'version.txt', 'ui', 'triggers', 'mods') {
    Copy-Item -LiteralPath (Join-Path $NewBuild $name) -Destination (Join-Path $stage $name) -Recurse -Force
}

if ($onWindows) {
    Compress-Archive -LiteralPath (
        Get-ChildItem -LiteralPath $stage | Select-Object -ExpandProperty FullName
    ) -DestinationPath (
        Join-Path $files $packageName
    ) -Force
} else {
    Copy-Item -LiteralPath (Join-Path $repo 'scripts/install.sh') -Destination $stage -Force
    & chmod +x (Join-Path $stage $boot) (Join-Path $stage 'install.sh')
    & tar -czf (Join-Path $files $packageName) -C $stage .
    if ($LASTEXITCODE -ne 0) { Write-Error 'tar could not pack the update' -ErrorAction Continue; exit 2 }
}

$packageHash = (Get-FileHash -LiteralPath (Join-Path $files $packageName) -Algorithm SHA256).Hash.ToLowerInvariant()
$sumsPath = Join-Path $files 'SHA256SUMS.txt'
[IO.File]::WriteAllText($sumsPath, "$packageHash  $packageName`n")

# a key for this run only, and the signature the release workflow makes: Ed25519 over
# "p2sr-update-v1 " and the checksums' SHA-256, as 128 hex digits.
$seed = New-Object byte[] 32
[Security.Cryptography.RandomNumberGenerator]::Create().GetBytes($seed)
$pkcs8 = [byte[]](
    0x30, 0x2e, 0x02, 0x01, 0x00, 0x30, 0x05, 0x06, 0x03, 0x2b, 0x65, 0x70, 0x04, 0x22, 0x04, 0x20
) + $seed
$keyPath = Join-Path $keyFolder 'key.der'
[IO.File]::WriteAllBytes($keyPath, $pkcs8)
$publicPath = Join-Path $keyFolder 'public.der'
& $openssl pkey -inform DER -in $keyPath -pubout -outform DER -out $publicPath
if ($LASTEXITCODE -ne 0) { Write-Error 'openssl could not make the public key' -ErrorAction Continue; exit 2 }
$publicKey = ConvertTo-Hex ([IO.File]::ReadAllBytes($publicPath) | Select-Object -Last 32)
$messagePath = Join-Path $keyFolder 'message'
$sumsHash = (Get-FileHash -LiteralPath $sumsPath -Algorithm SHA256).Hash.ToLowerInvariant()
[IO.File]::WriteAllText($messagePath, "p2sr-update-v1 $sumsHash")
$signaturePath = Join-Path $keyFolder 'signature'
& $openssl pkeyutl -sign -rawin -inkey $keyPath -keyform DER -in $messagePath -out $signaturePath
if ($LASTEXITCODE -ne 0) { Write-Error 'openssl could not sign' -ErrorAction Continue; exit 2 }
[IO.File]::WriteAllText(
    (Join-Path $files 'SHA256SUMS.txt.sig'), (ConvertTo-Hex ([IO.File]::ReadAllBytes($signaturePath))) + "`n"
)
Remove-Item -LiteralPath $keyFolder -Recurse -Force

# the fake server: GitHub's releases list at /releases, the assets at /download/<name>.
$requests = Join-Path $folder 'requests.txt'
$probe = [Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback, 0)
$probe.Start()
$port = $probe.LocalEndpoint.Port
$probe.Stop()
$origin = "http://127.0.0.1:$port"
$assets = @(
    $packageName, 'SHA256SUMS.txt', 'SHA256SUMS.txt.sig' |
        ForEach-Object { "{ `"name`": `"$_`", `"browser_download_url`": `"$origin/download/$_`" }" }
) -join ', '
$list = "[ { `"tag_name`": `"v$newVersion`", `"draft`": false, `"prerelease`": true, `"html_url`": `"https://github.com/aIIison/client/releases/tag/v$newVersion`", `"assets`": [ $assets ] } ]"
$server = Start-Job -ArgumentList $port, $requests, $files, $list -ScriptBlock {
    param($port, $requests, $files, $list)
    $listener = [Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback, $port)
    $listener.Start()
    while ($true) {
        $client = $listener.AcceptTcpClient()
        $stream = $client.GetStream()
        $reader = [IO.StreamReader]::new($stream)
        $head = @()
        while (($line = $reader.ReadLine())) { $head += $line }
        Add-Content -LiteralPath $requests -Value $head[0]
        $path = ($head[0] -split ' ')[1]
        $status = '200 OK'
        if ($path -like '/releases*') {
            $body = [Text.Encoding]::UTF8.GetBytes($list)
        } elseif (
            $path -like '/download/*' -and
                (Test-Path -LiteralPath (Join-Path $files ($path -replace '^/download/', '')))
        ) {
            $body = [IO.File]::ReadAllBytes((Join-Path $files ($path -replace '^/download/', '')))
        } else {
            $status = '404 Not Found'
            $body = [byte[]]@()
        }
        $answer = [Text.Encoding]::ASCII.GetBytes(
            "HTTP/1.1 $status`r`nContent-Length: $($body.Length)`r`nConnection: close`r`n`r`n"
        )
        $stream.Write($answer, 0, $answer.Length)
        $stream.Write($body, 0, $body.Length)
        $stream.Flush()
        $client.Close()
    }
}

$failures = 0
try {
    # -Installed with this run folder: the client in client/, its user data in "P2SR Client/"
    # ("p2sr-client/" on Linux).
    $run = Join-Path $folder 'run'
    $data = Join-Path $run $(if ($onWindows) { 'P2SR Client' } else { 'p2sr-client' })
    $client = Join-Path $run 'client'
    New-Item -ItemType Directory -Force -Path $data | Out-Null

    # console_details: the update check's lines (its toasts) are client details.
    Write-TestSettings $data "console_details = 1`nupdate_check.test_url = `"$origin/releases`"`nupdate_check.test_key = `"$publicKey`"`n"
    $arguments = @{
        Script = (Join-Path $PSScriptRoot 'auto_update.cfg'); DataFolder = $run; Installed = $true; Build = $Build
    }
    if ($Game) { $arguments.Game = $Game }
    $logs = Join-Path $data 'logs'

    # 1. the installed client stages the update.
    & (Join-Path $repo 'scripts/game_test.ps1') @arguments | Out-Null
    $first = $LASTEXITCODE -eq 0
    $console = Join-Path $logs 'console.log'
    $lines = if (Test-Path -LiteralPath $console) {
        @(Get-Content -LiteralPath $console | Where-Object { $_ -match '^\[p2sr\]\s+update check' })
    } else {
        @('no console.log')
    }
    $stagedMark = Join-Path $client 'update/staged.txt'
    $staged = if (Test-Path -LiteralPath $stagedMark) {
        (Get-Content -LiteralPath $stagedMark -TotalCount 1).Trim()
    } else {
        ''
    }
    Write-Host "run 1 ($oldVersion): game test $(if ($first) { 'passed' } else { 'failed' }); staged '$staged'"
    $lines | ForEach-Object { Write-Host "  $_" }
    if (-not $first) { $failures++ }
    if ($staged -ne $newVersion) { Write-Host "FAIL: $newVersion should be staged"; $failures++ }
    if (
        -not (
            $lines -match [regex]::Escape("toast: Update $newVersion downloaded: it installs the next time you start.")
        )
    ) {
        Write-Host 'FAIL: no download toast'; $failures++
    }

    # the staged files are the new build's.
    $stagedCore = Join-Path $client "update/staged/$core"
    if (
        -not (Test-Path -LiteralPath $stagedCore) -or
            (
                Get-FileHash -LiteralPath $stagedCore
            ).Hash -ne (
                Get-FileHash -LiteralPath (Join-Path $NewBuild $core)
            ).Hash
    ) {
        Write-Host 'FAIL: the staged core is not the new build'; $failures++
    }
    if (-not $onWindows) {
        foreach ($name in $boot, 'install.sh') {
            if (-not (Test-Executable (Join-Path $client "update/staged/$name"))) {
                Write-Host "FAIL: the staged $name has no execute bit"; $failures++
            }
        }

        # on Linux the client folder is also the user data folder: files of the player's own
        # in it, in mods/ and in triggers/ must outlast the swap.
        $playerFiles = @(
            'p2sr_test_player.txt', 'mods/p2sr_test_player_mod/readme.txt', 'triggers/p2sr_test_player.txt'
        ) |
            ForEach-Object { Join-Path $client $_ }
        foreach ($file in $playerFiles) {
            New-Item -ItemType Directory -Force -Path (Split-Path -Parent $file) | Out-Null
            [IO.File]::WriteAllText($file, "the player's own`n")
        }
    }

    # 2. the next start installs it: game_test installs -Build into client/ again, the boot
    # binary swaps the staged files in and starts the new p2sr.exe.
    Remove-Item -LiteralPath $console -Force -ErrorAction SilentlyContinue
    & (Join-Path $repo 'scripts/game_test.ps1') @arguments | Out-Null
    $second = $LASTEXITCODE -eq 0
    $lines = if (Test-Path -LiteralPath $console) {
        @(Get-Content -LiteralPath $console | Where-Object { $_ -match '^\[p2sr\]\s+update check' })
    } else {
        @('no console.log')
    }
    $installed = (Get-Content -LiteralPath (Join-Path $client 'version.txt') -TotalCount 1).Trim()

    # what the boot and the new core say.
    $bootLines = @()
    foreach ($name in 'p2sr.previous.log', 'p2sr.log') {
        $path = Join-Path $logs $name
        if (Test-Path -LiteralPath $path) {
            $bootLines += @(
                Get-Content -LiteralPath $path |
                    Where-Object {
                        $_ -match "$([regex]::Escape($boot)) .* starting|update .* install|updated $([regex]::Escape($boot))|core .* loaded"
                    }
            )
        }
    }
    Write-Host "run 2: game test $(if ($second) { 'passed' } else { 'failed' }); client folder holds $installed"
    $bootLines | ForEach-Object { Write-Host "  $_" }
    $lines | ForEach-Object { Write-Host "  $_" }
    if (-not $second) { $failures++ }
    if ($installed -ne $newVersion) { Write-Host "FAIL: the client folder should hold $newVersion"; $failures++ }
    if (
        (
            Get-FileHash -LiteralPath (Join-Path $client $boot)
        ).Hash -ne (
            Get-FileHash -LiteralPath (Join-Path $NewBuild $boot)
        ).Hash
    ) {
        Write-Host "FAIL: $boot is not the new one"; $failures++
    }
    if (-not ($bootLines -match [regex]::Escape("update $newVersion installed; starting it"))) {
        Write-Host 'FAIL: the boot did not install the update'; $failures++
    }
    if (-not ($bootLines -match [regex]::Escape("$boot $newVersion starting"))) {
        Write-Host "FAIL: the new $boot did not start"; $failures++
    }
    if (-not $onWindows) {
        if (-not (Test-Executable (Join-Path $client $boot))) {
            Write-Host "FAIL: the installed $boot has no execute bit"; $failures++
        }
        foreach ($file in $playerFiles) {
            if (-not (Test-Path -LiteralPath $file)) {
                Write-Host "FAIL: the player's $($file.Substring($client.Length + 1)) is gone"; $failures++
            }
        }
    }

    # Windows: the boot logs the core it loaded. Linux: the boot execs the game, which preloads
    # the core, so the core's own p2sr_status header names its version.
    $coreLoaded = if ($onWindows) {
        $bootLines -match [regex]::Escape("core $newVersion loaded")
    } else {
        (Test-Path -LiteralPath $console) -and
            (Select-String -LiteralPath $console -SimpleMatch "[p2sr] p2sr ${newVersion}: started" -Quiet)
    }
    if (-not $coreLoaded) { Write-Host 'FAIL: the new core did not load'; $failures++ }
    if (-not ($lines -match [regex]::Escape("toast: Updated to version $newVersion."))) {
        Write-Host 'FAIL: no updated toast'; $failures++
    }
    if (Test-Path -LiteralPath (Join-Path $client 'update/staged.txt')) {
        Write-Host 'FAIL: the update is still staged'; $failures++
    }

    $asked = if (Test-Path -LiteralPath $requests) { @(Get-Content -LiteralPath $requests) } else { @() }
    Write-Host "requests: $($asked -join '; ')"
    if (@($asked | Where-Object { $_ -like "GET /download/$packageName*" }).Count -ne 1) {
        Write-Host 'FAIL: the package should be downloaded exactly once'; $failures++
    }
} finally {
    Stop-Job -Job $server -ErrorAction SilentlyContinue
    Remove-Job -Job $server -Force -ErrorAction SilentlyContinue
    Remove-Item -LiteralPath $folder -Recurse -Force -ErrorAction Continue
}

if ($failures) { exit 1 }
Write-Host 'PASS'
exit 0
