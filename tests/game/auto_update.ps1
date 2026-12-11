#!/usr/bin/env pwsh
# auto_update (#1028): the whole automatic update on Windows, hidden. A fake release server on
# 127.0.0.1 (honoured only in test mode, through update_check.test_url) offers a newer
# pre-release whose SHA256SUMS.txt is signed with a key made for this run (update_check.test_key);
# the package is -NewBuild's files, zipped as package.ps1 does. Two game runs through
# scripts/game_test.ps1 -Installed, sharing one user data folder and one client folder, both in
# a temporary folder:
#   1. the installed client (-Build) downloads, checks and stages the update and says so;
#   2. its boot binary swaps the update in at the next start and starts the new one, which says
#      it was updated.
# The runs use a desktop of their own (-OwnDesktop), which the new p2sr.exe the boot starts
# stays on. Needs two release builds, the installed one older than the new one, and openssl
# (Git for Windows has it). Exit code 0 when every check holds, 2 when it can't run.
#
#   $env:P2SR_VERSION = '0.1.1-rc.1'; powershell -File scripts/build.ps1 -SkipTests
#   (copy p2sr.exe, p2sr_core.dll, version.txt, ui, triggers and mods from the build to a folder)
#   $env:P2SR_VERSION = '0.1.0'; powershell -File scripts/build.ps1 -SkipTests
#   powershell -File tests/game/auto_update.ps1 -NewBuild <that folder>
param(
    [Parameter(Mandatory = $true)][string]$NewBuild,
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
if (-not $Build) { $Build = Join-Path $repo 'build/vs2022-x86/Release' }
$oldVersion = (Get-Content -LiteralPath (Join-Path $Build 'version.txt') -TotalCount 1).Trim()
$newVersion = (Get-Content -LiteralPath (Join-Path $NewBuild 'version.txt') -TotalCount 1).Trim()
if ($oldVersion -like '0.0.0*' -or $newVersion -like '0.0.0*' -or $oldVersion -eq $newVersion) {
    Write-Error "needs two release builds, the new one newer: -Build is $oldVersion, -NewBuild is $newVersion"
    exit 2
}

$openssl = (Get-Command openssl -ErrorAction SilentlyContinue | Select-Object -First 1 -ExpandProperty Source)
foreach ($candidate in 'C:\Program Files\Git\usr\bin\openssl.exe', 'C:\Program Files\Git\mingw64\bin\openssl.exe') {
    if (-not $openssl -and (Test-Path -LiteralPath $candidate)) { $openssl = $candidate }
}
if (-not $openssl) { Write-Error 'openssl not found; install Git for Windows'; exit 2 }

function ConvertTo-Hex([byte[]]$Bytes) { -join ($Bytes | ForEach-Object { $_.ToString('x2') }) }

$folder = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-autoupdate-' + [guid]::NewGuid().ToString('N').Substring(0, 8))
$files = Join-Path $folder 'release'
$keyFolder = Join-Path $folder 'key'
New-Item -ItemType Directory -Force -Path $files, $keyFolder | Out-Null

# the package: the new build's client files, zipped as scripts/package.ps1 does.
$packageName = "p2sr-client-$newVersion-win32.zip"
$stage = Join-Path $folder 'stage'
New-Item -ItemType Directory -Force -Path $stage | Out-Null
foreach ($name in 'p2sr.exe', 'p2sr_core.dll', 'version.txt', 'ui', 'triggers', 'mods') {
    Copy-Item -LiteralPath (Join-Path $NewBuild $name) -Destination (Join-Path $stage $name) -Recurse -Force
}
Compress-Archive -LiteralPath (Get-ChildItem -LiteralPath $stage | Select-Object -ExpandProperty FullName) -DestinationPath (Join-Path $files $packageName) -Force
$packageHash = (Get-FileHash -LiteralPath (Join-Path $files $packageName) -Algorithm SHA256).Hash.ToLowerInvariant()
$sumsPath = Join-Path $files 'SHA256SUMS.txt'
[IO.File]::WriteAllText($sumsPath, "$packageHash  $packageName`n")

# a key for this run only, and the signature the release workflow makes: Ed25519 over
# "p2sr-update-v1 " and the checksums' SHA-256, as 128 hex digits.
$seed = New-Object byte[] 32
[Security.Cryptography.RandomNumberGenerator]::Create().GetBytes($seed)
$pkcs8 = [byte[]](0x30, 0x2e, 0x02, 0x01, 0x00, 0x30, 0x05, 0x06, 0x03, 0x2b, 0x65, 0x70, 0x04, 0x22, 0x04, 0x20) + $seed
$keyPath = Join-Path $keyFolder 'key.der'
[IO.File]::WriteAllBytes($keyPath, $pkcs8)
$publicPath = Join-Path $keyFolder 'public.der'
& $openssl pkey -inform DER -in $keyPath -pubout -outform DER -out $publicPath
if ($LASTEXITCODE -ne 0) { Write-Error 'openssl could not make the public key'; exit 2 }
$publicKey = ConvertTo-Hex ([IO.File]::ReadAllBytes($publicPath) | Select-Object -Last 32)
$messagePath = Join-Path $keyFolder 'message'
$sumsHash = (Get-FileHash -LiteralPath $sumsPath -Algorithm SHA256).Hash.ToLowerInvariant()
[IO.File]::WriteAllText($messagePath, "p2sr-update-v1 $sumsHash")
$signaturePath = Join-Path $keyFolder 'signature'
& $openssl pkeyutl -sign -rawin -inkey $keyPath -keyform DER -in $messagePath -out $signaturePath
if ($LASTEXITCODE -ne 0) { Write-Error 'openssl could not sign'; exit 2 }
[IO.File]::WriteAllText((Join-Path $files 'SHA256SUMS.txt.sig'), (ConvertTo-Hex ([IO.File]::ReadAllBytes($signaturePath))) + "`n")
Remove-Item -LiteralPath $keyFolder -Recurse -Force

# the fake server: GitHub's releases list at /releases, the assets at /download/<name>.
$requests = Join-Path $folder 'requests.txt'
$probe = [Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback, 0)
$probe.Start()
$port = $probe.LocalEndpoint.Port
$probe.Stop()
$origin = "http://127.0.0.1:$port"
$assets = @($packageName, 'SHA256SUMS.txt', 'SHA256SUMS.txt.sig' | ForEach-Object { "{ `"name`": `"$_`", `"browser_download_url`": `"$origin/download/$_`" }" }) -join ', '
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
        } elseif ($path -like '/download/*' -and (Test-Path -LiteralPath (Join-Path $files ($path -replace '^/download/', '')))) {
            $body = [IO.File]::ReadAllBytes((Join-Path $files ($path -replace '^/download/', '')))
        } else {
            $status = '404 Not Found'
            $body = [byte[]]@()
        }
        $answer = [Text.Encoding]::ASCII.GetBytes("HTTP/1.1 $status`r`nContent-Length: $($body.Length)`r`nConnection: close`r`n`r`n")
        $stream.Write($answer, 0, $answer.Length)
        $stream.Write($body, 0, $body.Length)
        $stream.Flush()
        $client.Close()
    }
}

$failures = 0
try {
    # -Installed with this run folder: the client in client/, its user data in "P2SR Client/".
    $run = Join-Path $folder 'run'
    $data = Join-Path $run 'P2SR Client'
    $client = Join-Path $run 'client'
    New-Item -ItemType Directory -Force -Path $data | Out-Null
    [IO.File]::WriteAllText((Join-Path $data 'config.ini'), "version = 2`nupdate_check.test_url = `"$origin/releases`"`nupdate_check.test_key = `"$publicKey`"`n")
    $arguments = @{ Script = (Join-Path $PSScriptRoot 'auto_update.cfg'); DataFolder = $run; Installed = $true; OwnDesktop = $true; Build = $Build }
    if ($Game) { $arguments.Game = $Game }
    $logs = Join-Path $data 'logs'

    # 1. the installed client stages the update.
    & (Join-Path $repo 'scripts/game_test.ps1') @arguments | Out-Null
    $first = $LASTEXITCODE -eq 0
    $console = Join-Path $logs 'console.log'
    $lines = if (Test-Path -LiteralPath $console) { @(Get-Content -LiteralPath $console | Where-Object { $_ -match '^\[p2sr\]\s+update check' }) } else { @('no console.log') }
    $stagedMark = Join-Path $client 'update/staged.txt'
    $staged = if (Test-Path -LiteralPath $stagedMark) { (Get-Content -LiteralPath $stagedMark -TotalCount 1).Trim() } else { '' }
    Write-Host "run 1 ($oldVersion): game test $(if ($first) { 'passed' } else { 'failed' }); staged '$staged'"
    $lines | ForEach-Object { Write-Host "  $_" }
    if (-not $first) { $failures++ }
    if ($staged -ne $newVersion) { Write-Host "FAIL: $newVersion should be staged"; $failures++ }
    if (-not ($lines -match [regex]::Escape("toast: Update $newVersion downloaded: it installs the next time you start."))) { Write-Host 'FAIL: no download toast'; $failures++ }
    $stagedCore = Join-Path $client 'update/staged/p2sr_core.dll'
    if (-not (Test-Path -LiteralPath $stagedCore) -or (Get-FileHash -LiteralPath $stagedCore).Hash -ne (Get-FileHash -LiteralPath (Join-Path $NewBuild 'p2sr_core.dll')).Hash) {
        Write-Host 'FAIL: the staged core is not the new build'; $failures++
    }

    # 2. the next start installs it: game_test installs -Build into client/ again, the boot
    # binary swaps the staged files in and starts the new p2sr.exe.
    Remove-Item -LiteralPath $console -Force -ErrorAction SilentlyContinue
    & (Join-Path $repo 'scripts/game_test.ps1') @arguments | Out-Null
    $second = $LASTEXITCODE -eq 0
    $lines = if (Test-Path -LiteralPath $console) { @(Get-Content -LiteralPath $console | Where-Object { $_ -match '^\[p2sr\]\s+update check' }) } else { @('no console.log') }
    $installed = (Get-Content -LiteralPath (Join-Path $client 'version.txt') -TotalCount 1).Trim()
    $bootLines = @()
    foreach ($name in 'p2sr.previous.log', 'p2sr.log') {
        $path = Join-Path $logs $name
        if (Test-Path -LiteralPath $path) { $bootLines += @(Get-Content -LiteralPath $path | Where-Object { $_ -match 'p2sr\.exe .* starting|update .* install|updated p2sr\.exe|core .* loaded' }) }
    }
    Write-Host "run 2: game test $(if ($second) { 'passed' } else { 'failed' }); client folder holds $installed"
    $bootLines | ForEach-Object { Write-Host "  $_" }
    $lines | ForEach-Object { Write-Host "  $_" }
    if (-not $second) { $failures++ }
    if ($installed -ne $newVersion) { Write-Host "FAIL: the client folder should hold $newVersion"; $failures++ }
    if ((Get-FileHash -LiteralPath (Join-Path $client 'p2sr.exe')).Hash -ne (Get-FileHash -LiteralPath (Join-Path $NewBuild 'p2sr.exe')).Hash) { Write-Host 'FAIL: p2sr.exe is not the new one'; $failures++ }
    if (-not ($bootLines -match [regex]::Escape("update $newVersion installed; starting it"))) { Write-Host 'FAIL: the boot did not install the update'; $failures++ }
    if (-not ($bootLines -match [regex]::Escape("p2sr.exe $newVersion starting"))) { Write-Host 'FAIL: the new p2sr.exe did not start'; $failures++ }
    if (-not ($bootLines -match [regex]::Escape("core $newVersion loaded"))) { Write-Host 'FAIL: the new core did not load'; $failures++ }
    if (-not ($lines -match [regex]::Escape("toast: Updated to version $newVersion."))) { Write-Host 'FAIL: no updated toast'; $failures++ }
    if (Test-Path -LiteralPath (Join-Path $client 'update/staged.txt')) { Write-Host 'FAIL: the update is still staged'; $failures++ }

    $asked = if (Test-Path -LiteralPath $requests) { @(Get-Content -LiteralPath $requests) } else { @() }
    Write-Host "requests: $($asked -join '; ')"
    if (@($asked | Where-Object { $_ -like "GET /download/$packageName*" }).Count -ne 1) { Write-Host 'FAIL: the package should be downloaded exactly once'; $failures++ }
} finally {
    Stop-Job -Job $server -ErrorAction SilentlyContinue
    Remove-Job -Job $server -Force -ErrorAction SilentlyContinue
    Remove-Item -LiteralPath $folder -Recurse -Force -ErrorAction SilentlyContinue
}

if ($failures) { exit 1 }
Write-Host 'PASS'
exit 0
