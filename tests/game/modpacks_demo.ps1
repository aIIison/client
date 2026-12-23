#!/usr/bin/env pwsh
# The demos record every mounted modpack and its manifest hash: runs
# tests/game/modpacks_demo.cfg through scripts/game_test.ps1 with two
# modpacks of the test's own, then checks mpd.dem with the build's
# demo_validator: it passes, lists mpd_a with the hash p2sr_modpacks printed
# (the expected BLAKE3 of its manifest) at its start, and both modpacks at the tick mpd_b was switched on. Exit
# code 0 when every check passed.
#
#   powershell -NoProfile -File tests/game/modpacks_demo.ps1
param(
    [string]$Build = '',
    [string]$Game = '',
    # keep the run's user data folder (logs, captures) after a pass
    [switch]$KeepData
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/game_process.ps1')
if (-not $Build) {
    $Build = if ($onWindows) { Join-Path $repo 'build/vs2022-x86/Release' } else { Join-Path $repo 'build/linux-x86' }
}

$validator = Join-Path $Build $(if ($onWindows) { 'demo_validator.exe' } else { 'demo_validator' })
if (-not (Test-Path -LiteralPath $validator)) {
    Write-Host "skipped: no $validator; run scripts/build.ps1 first"; exit 2
}

# the run's own user data, never the player's: two modpacks of one material
# each, mpd_a on and mpd_b off.
$data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-data-' + [guid]::NewGuid().ToString('N'))
foreach ($pack in 'mpd_a', 'mpd_b') {
    $folder = Join-Path $data "modpacks/$pack/materials/p2sr_test"
    New-Item -ItemType Directory -Force -Path $folder | Out-Null
    [IO.File]::WriteAllText(
        (Join-Path $folder "$pack.vmt"), "`"UnlitGeneric`"`n{`n`t`"`$basetexture`" `"p2sr_test/$pack`"`n}`n"
    )
}

$data = (Resolve-Path -LiteralPath $data).Path
$leaf = Split-Path -Leaf $data
Write-TestSettings $data "modpacks.order = `"mpd_a:1,mpd_b:0`"`n"
$script = Join-Path $data 'modpacks_demo.cfg'
[IO.File]::WriteAllText(
    $script, (Get-Content -LiteralPath (Join-Path $PSScriptRoot 'modpacks_demo.cfg') -Raw).Replace('{LEAF}', $leaf)
)

$arguments = @{ Script = $script; DataFolder = $data; TimeoutSeconds = 300 }
if ($Build) { $arguments.Build = $Build }
if ($Game) { $arguments.Game = $Game }
$run = Start-Job -ScriptBlock {
    param($gameTest, $arguments)
    & $gameTest @arguments 6>&1 | ForEach-Object { "$_" }
    "game test exit $LASTEXITCODE"
} -ArgumentList (Join-Path $repo 'scripts/game_test.ps1'), $arguments

# "record" writes into the test profile, which goes when the game closes:
# the demos are copied out at the cfg's mpd_copy line.
$copied = Join-Path $data 'recorded'
New-Item -ItemType Directory -Force -Path $copied | Out-Null
$profiles = Join-Path ([IO.Path]::GetTempPath()) 'p2sr-test'
$deadline = (Get-Date).AddSeconds(295)
$profile = $null
while (
    (Get-Date) -lt $deadline -and $run.State -eq 'Running' -and -not (Test-Path -LiteralPath (Join-Path $copied 'done'))
) {
    Start-Sleep -Milliseconds 100
    if (-not $profile) {
        foreach ($folder in Get-ChildItem -LiteralPath $profiles -Directory -ErrorAction SilentlyContinue) {
            $console = Join-Path $folder.FullName 'portal2/console.log'
            if (
                (Test-Path -LiteralPath $console) -and
                    (Select-String -LiteralPath $console -SimpleMatch $leaf -Quiet -ErrorAction SilentlyContinue)
            ) {
                $profile = Join-Path $folder.FullName 'portal2'; break
            }
        }
        continue
    }
    if (
        Select-String -LiteralPath (
            Join-Path $profile 'console.log'
        ) -SimpleMatch "mpd_copy $leaf" -Quiet -ErrorAction SilentlyContinue
    ) {
        Get-ChildItem -LiteralPath $profile -Filter 'mpd*.dem' | Copy-Item -Destination $copied
        New-Item -ItemType File -Path (Join-Path $copied 'done') | Out-Null
    }
}

$output = Receive-Job -Job $run -Wait
Remove-Job -Job $run
$output | ForEach-Object { Write-Host $_ }

$failed = $false
function Test-Check([string]$name, [bool]$ok, [string]$detail) {
    if ($ok) { Write-Host "ok: $name" } else { Write-Host "FAIL: $name ($detail)"; $script:failed = $true }
}

Test-Check 'the game test passed' (
    @($output -match 'game test exit 0').Count -eq 1
) (
    ($output | Select-Object -Last 3) -join ' | '
)

# the hash p2sr_modpacks printed for mpd_a, and for mpd_b once mounted.
$log = Get-Content -LiteralPath (Join-Path $data 'logs/console.log') -ErrorAction SilentlyContinue
$hashes = @{}
$pack = $null
foreach ($line in $log) {
    $named = [regex]::Match($line, '^\s*(mpd_[ab]): on')
    if ($named.Success) { $pack = $named.Groups[1].Value; continue }
    $manifest = [regex]::Match($line, '^\s*manifest ([0-9a-f]{64}),')
    if ($manifest.Success -and $pack) { $hashes[$pack] = $manifest.Groups[1].Value }
}

Test-Check 'p2sr_modpacks printed both manifest hashes' (
    $hashes.ContainsKey('mpd_a') -and $hashes.ContainsKey('mpd_b')
) (
    ($log -match 'mpd_|manifest') -join ' | '
)

# BLAKE3 of each manifest's one line, "materials/p2sr_test/<pack>.vmt <its BLAKE3>\n",
# worked out apart from the client.
$expected = @{
    mpd_a = 'ed497ad186adeec3bd60c7c8aec6cffde24d15b412e1fd5b26942125b5cfceb9'
    mpd_b = '6856ed7741394464949486b0b14b963a90c144c3ee8a8c97c8e83b5572ce059f'
}

Test-Check 'the manifest hashes are the expected BLAKE3' (
    $hashes['mpd_a'] -eq $expected.mpd_a -and $hashes['mpd_b'] -eq $expected.mpd_b
) "mpd_a $($hashes['mpd_a']), mpd_b $($hashes['mpd_b'])"

$demo = Join-Path $copied 'mpd.dem'
if (-not (Test-Path -LiteralPath $demo)) {
    Test-Check 'mpd.dem was recorded' $false $demo
} else {
    $report = @(& $validator --allow-development --report $demo)
    $passed = $LASTEXITCODE -eq 0
    $report | ForEach-Object { Write-Host "  $_" }
    $detail = (@($report -match 'modpack|signature|problem') | Select-Object -First 8) -join ' | '
    Test-Check 'mpd.dem passes the validator' $passed $detail
    Test-Check 'mpd.dem lists mpd_a and its hash at the start' (
        @($report -match "^  report: start, tick \d+: modpack mpd_a $($hashes['mpd_a'])$").Count -eq 1 -and
            @($report -match '^  report: start, tick \d+: modpack ').Count -eq 1
    ) $detail
    $changeA = @($report -match "^  report: change at tick \d+: modpack mpd_a $($hashes['mpd_a'])$")
    $changeB = @($report -match "^  report: change at tick \d+: modpack mpd_b $($hashes['mpd_b'])$")
    Test-Check 'mpd.dem lists both modpacks when mpd_b was switched on' (
        $changeA.Count -ge 1 -and $changeB.Count -ge 1
    ) $detail
}

# the level loading again goes on into mpd_2.dem, which starts with both.
$next = Join-Path $copied 'mpd_2.dem'
if (Test-Path -LiteralPath $next) {
    $report = @(& $validator --allow-development --report $next)
    $passed = $LASTEXITCODE -eq 0
    $detail = (@($report -match 'modpack|signature|problem') | Select-Object -First 8) -join ' | '
    Test-Check 'mpd_2.dem passes the validator and starts with both modpacks' (
        $passed -and @($report -match "^  report: start, tick \d+: modpack mpd_[ab] ").Count -eq 2
    ) $detail
}

if ($failed) {
    Write-Host 'FAIL'
    exit 1
}

if (-not $KeepData) { Remove-Item -LiteralPath $data -Recurse -Force -ErrorAction Continue }
Write-Host 'PASS'
exit 0
