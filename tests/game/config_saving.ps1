#!/usr/bin/env pwsh
# The player's options and binds outlive a crash, a savestate load and a quit, and no value the client
# holds only for a while lands in the game's config. Hidden, in two starts of the game that share one user
# data folder. Exit code 0 when every check holds, 2 when it can't run.
#
#   powershell -File tests/game/config_saving.ps1
param(
    [string]$Build = '',
    [string]$Game = '',
    [int]$TimeoutSeconds = 300,
    [switch]$KeepData
)

# The two starts:
#   1. at the main menu: an option, a key and a client setting change, with Fullbright and a custom action on.
#      a few seconds later the test ends its own game the hard way, as a crash would;
#   2. the game starts with the config.cfg the first one left. both changes are there. in a map a savestate
#      is made, the option, the key and the setting change, and the savestate is loaded: the changes stay.
#      then the game quits with Fullbright on, slow walk held, a viewsnap armed and a custom action on that sets
#      the same sensitivity.
# The player's own config can't be reached: the test profile's config.cfg starts read-only, as in every run
# (docs/testing.md), so Steam Cloud's copy never gets in. it is made writable only once the client has turned
# the game's cloud config off, which a config of another name proves first ("[Cloud]" lines).

$ErrorActionPreference = 'Stop'
$onWindows = ($PSVersionTable.PSEdition -eq 'Desktop') -or $IsWindows
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repo 'scripts/lib/game_process.ps1')

if (-not $Build) {
    $Build = Join-Path $repo $(if ($onWindows) { 'build/vs2022-x86/Release' } else { 'build/linux-x86/Release' })
}

$boot = Join-Path $Build $(if ($onWindows) { 'p2sr.exe' } else { 'p2sr' })
if (-not (Test-Path -LiteralPath $boot)) { Write-Host "no boot binary at $boot; run scripts/build.ps1 first"; exit 2 }
if (-not $Game) { try { $Game = Find-GameRoot } catch { Write-Host 'Portal 2 not found; pass -Game <folder>.'; exit 2 } }

$data = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-data-' + [guid]::NewGuid().ToString('N'))
$logs = Join-Path $data 'logs'
$profileFiles = Join-Path $data 'profile'
$keptConfig = Join-Path $profileFiles 'cfg/config.cfg'
New-Item -ItemType Directory -Force -Path $logs, (Split-Path -Parent $keptConfig) | Out-Null
Initialize-TestConfig -UserData $data -FpsMax 60

# a snap for the map of the second start.
$routes = Join-Path $data 'viewsnaps/user'
New-Item -ItemType Directory -Force -Path $routes | Out-Null
$step = '{ "kind": "mini", "lock": "both", "from_pitch": 0, "from_yaw": -90, "to_pitch": -19.9065, "to_yaw": 174.831, "turn": 0, "hint": "" }'
[IO.File]::WriteAllText((Join-Path $routes 'sp_a3_jump_intro.viewsnaps.json'),
    "{ ""version"": 3, ""routes"": [ { ""name"": ""Config test"", ""maps"": [ ""sp_a3_jump_intro"" ], ""steps"": [ $step ] } ] }")

# a toggle that holds two game options, one of them a viewsnap's too, and a client setting.
[IO.File]::WriteAllText((Join-Path $data 'custom_actions.json'),
    '{ "version": 1, "actions": [ { "id": 1, "name": "Quiet", "mode": "toggle", "only_in": "", "steps": [ { "kind": "option", "row": "snd_musicvolume", "value": "35" }, { "kind": "option", "row": "sensitivity", "value": "1" }, { "kind": "setting", "row": "viewsnap_hint", "value": "0" } ] } ] }')

# -- the two scripts --

# a config of another name goes nowhere near the cloud; then the test makes config.cfg writable.
$unlock = @('p2sr_wait 30', 'developer 1', 'host_writeconfig p2sr_cloud_check.cfg', 'p2sr_wait 30', 'developer 0',
    'echo p2sr_config unlock', 'p2sr_wait_seconds 4')

$crash = $unlock + @(
    'p2sr_options set sensitivity 1.25',
    'p2sr_options bind +jump KP_5',
    'p2sr_setting_toggle fullbright',
    'p2sr_wait_seconds 1',
    '+p2sr_action 1',
    'p2sr_wait_seconds 5',
    'echo p2sr_config held',
    'sensitivity',
    'echo p2sr_config ready',
    'p2sr_wait_seconds 60'
)

$quit = @('p2sr_wait 30', 'echo p2sr_config restarted', 'sensitivity', 'snd_musicvolume', 'p2sr_debug_binds') + $unlock + @(
    'p2sr_feature viewsnaps 1',
    'p2sr_mode practice',
    'map sp_a3_jump_intro',
    'p2sr_wait_event level_start 240',
    'p2sr_wait 60',
    'p2sr_savestate save 1',
    'p2sr_wait_seconds 1',
    'p2sr_options set sensitivity 2.5',
    'p2sr_options set fps_max 77',
    'bind KP_5 +duck',
    'p2sr_setting_toggle viewsnap_auto_divider',
    'p2sr_wait_seconds 1',
    'echo p2sr_config changed',
    'sensitivity',
    'p2sr_savestate load 1',
    'p2sr_wait_seconds 2',
    'echo p2sr_config loaded',
    'sensitivity',
    'fps_max',
    'snd_musicvolume',
    'p2sr_debug_binds',
    'echo p2sr_config hold',
    '+p2sr_setting_on slow_walk',
    'p2sr_viewsnap next',
    'p2sr_wait_seconds 1',
    'sensitivity',
    '+p2sr_action 1',
    'p2sr_wait_seconds 2',
    'echo p2sr_config held_twice',
    'sensitivity',
    'snd_musicvolume',
    'p2sr_viewsnap status',
    'cl_forwardspeed',
    'mat_ambient_light_r',
    'quit',
    'p2sr_wait_seconds 60'
)

# -- running one start --

# the game's own lines so far; it still writes the file.
function Get-ConsoleLines($Started) {
    $console = Join-Path $Started.Profile 'console.log'
    if (-not (Test-Path -LiteralPath $console)) { return @() }
    $stream = [IO.File]::Open($console, 'Open', 'Read', 'ReadWrite')
    try { return @((New-Object IO.StreamReader($stream)).ReadToEnd() -split "`r?`n") } finally { $stream.Dispose() }
}

# makes config.cfg writable, once the game has shown that nothing it writes goes to the cloud.
function Unlock-Config($Started, $Lines) {
    $wrote = @($Lines | Where-Object { $_ -match 'Host_WriteConfiguration: Wrote cfg/p2sr_cloud_check\.cfg' }).Count
    $clouded = @($Lines | Where-Object { $_ -match '\[Cloud\]: \w+ saving' }).Count
    if (-not $wrote -or $clouded) { throw 'the game would write its config to the cloud; config.cfg stays read-only' }

    $config = Join-Path $Started.Profile 'cfg/config.cfg'
    if ($onWindows) { [IO.File]::SetAttributes($config, [IO.FileAttributes]::Normal) } else { & chmod 0644 $config }
}

# runs one script until its "ready" line (then the game is ended there and then) or until the game has quit,
# and keeps its config.cfg for the next start. returns the console's lines.
function Invoke-Start([string]$Name, [string[]]$Script, [switch]$InstantSavestates) {
    $path = Join-Path $data "$Name.cfg"
    Set-Content -LiteralPath $path -Value ($Script -join "`n") -Encoding ASCII
    Initialize-TestConfig -UserData $data -FpsMax 60 -InstantSavestates:$InstantSavestates
    $answer = @{ P2SR_INSTANT_ANSWER = $(if ($InstantSavestates) { 'with' } else { 'without' }) }

    $started = Start-BackgroundGame -GameRoot $Game -Boot $boot -ArgumentList @(
        '-p2sr_data', $data, '-p2sr_test', $path
    ) -Job ('config-saving-' + [guid]::NewGuid().ToString('N').Substring(0, 8)) -Environment $answer -ProfileFiles $profileFiles
    Write-Host "started Portal 2 (pid $($started.Root)), hidden, for '$Name'"

    try {
        $unlocked = $false
        $deadline = (Get-Date).AddSeconds($TimeoutSeconds)

        while ((Get-Date) -lt $deadline -and (Test-BackgroundGameRunning $started)) {
            $lines = Get-ConsoleLines $started
            if (-not $unlocked -and ($lines -contains 'p2sr_config unlock ' -or $lines -contains 'p2sr_config unlock')) {
                Unlock-Config $started $lines
                $unlocked = $true
            }

            if (@($lines | Where-Object { $_ -match '^p2sr_config ready' }).Count) {
                Stop-Process -Id $started.Root -Force
                Wait-Process -Id $started.Root -Timeout 30 -ErrorAction SilentlyContinue
                break
            }

            Start-Sleep -Milliseconds 250
        }

        $lines = Get-ConsoleLines $started
        Copy-Item -LiteralPath (Join-Path $started.Profile 'cfg/config.cfg') -Destination $keptConfig -Force
        Copy-Item -LiteralPath $keptConfig -Destination (Join-Path $data "$Name-config.cfg") -Force
        Copy-Item -LiteralPath (Join-Path $data 'settings.ini') -Destination (Join-Path $data "$Name-settings.ini") -Force
        Set-Content -LiteralPath (Join-Path $logs "$Name-console.log") -Value $lines -Encoding UTF8

        return $lines
    } finally {
        Stop-BackgroundGame $started
    }
}

# -- the checks --

$failures = 0
function Test-Check([string]$Name, [bool]$Holds, [string]$Detail = '') {
    Write-Host "$(if ($Holds) { 'ok  ' } else { 'FAIL' }) $Name$(if ($Detail) { " ($Detail)" })"
    if (-not $Holds) { $script:failures++ }
}

# the value a config.cfg sets a variable to; empty for none.
function Get-ConfigValue([string]$Name, [string]$Variable) {
    $found = Select-String -LiteralPath (Join-Path $data "$Name-config.cfg") -Pattern "^`"?$Variable`"? `"(.*)`"" | Select-Object -First 1
    if ($found) { return $found.Matches[0].Groups[1].Value }
    return ''
}

function Test-ConfigValue([string]$What, [string]$Name, [string]$Variable, [string]$Wanted) {
    $value = Get-ConfigValue $Name $Variable
    Test-Check $What ($value -eq $Wanted) "$Variable is '$value'"
}

function Test-ConfigBind([string]$What, [string]$Name, [string]$Key, [string]$Command) {
    $value = Get-ConfigValue $Name "bind `"$Key`""
    Test-Check $What ($value -eq $Command) "$Key is '$value'"
}

# what the game says a variable is, after a marker of the script's.
function Get-LiveValue($Lines, [string]$Marker, [string]$Variable) {
    $after = $false
    foreach ($line in $Lines) {
        if ($line -match "^p2sr_config $Marker") { $after = $true }
        if ($after -and $line -match "^`"$Variable`" = `"([^`"]*)`"") { return $Matches[1] }
    }
    return ''
}

# the player's cloud folder, by its files' sizes and dates. read only.
function Get-CloudState {
    if (-not $onWindows) { return '' }
    $steam = (Get-ItemProperty -LiteralPath 'HKCU:\Software\Valve\Steam' -Name SteamPath -ErrorAction SilentlyContinue).SteamPath
    $files = @(Get-ChildItem -Path "$steam/userdata/*/620/remote/cfg/*" -File -ErrorAction SilentlyContinue)
    return ($files | ForEach-Object { "$($_.Name) $($_.Length) $($_.LastWriteTimeUtc.Ticks)" }) -join '; '
}

Wait-NoOtherGame
$cloud = Get-CloudState

try {
    $first = Invoke-Start 'crash' $crash

    # a build that can't hook the game's writer would leave what the action held in the file.
    $own = Get-ConfigValue 'crash' 'snd_musicvolume'
    $text = [IO.File]::ReadAllText($keptConfig) -replace '(?m)^"?snd_musicvolume"? ".*"', 'snd_musicvolume "0.35"'
    [IO.File]::WriteAllText($keptConfig, $text)

    $second = Invoke-Start 'quit' $quit -InstantSavestates
    $cloudAfter = Get-CloudState

    Test-Check 'a custom action holds the option at the crash' ((Get-LiveValue $first 'held' 'sensitivity') -eq '1')
    Test-ConfigValue 'a crash keeps a changed option' 'crash' 'sensitivity' '1.25'
    Test-ConfigBind 'a crash keeps a changed key' 'crash' 'KP_5' '+jump'
    Test-Check 'the next start has the option' ((Get-LiveValue $second 'restarted' 'sensitivity') -eq '1.25')
    $music = Get-LiveValue $second 'restarted' 'snd_musicvolume'
    Test-Check 'the next start puts back what a config kept of a held option' ($own -ne '0.35' -and [double]$music -eq [double]$own) "snd_musicvolume is '$music'"

    Test-Check 'the option changes before the load' ((Get-LiveValue $second 'changed' 'sensitivity') -eq '2.5')
    Test-Check 'a savestate load leaves the option' ((Get-LiveValue $second 'loaded' 'sensitivity') -eq '2.5')
    Test-Check 'a savestate load leaves the FPS cap' ((Get-LiveValue $second 'loaded' 'fps_max') -eq '77')
    Test-ConfigBind 'a savestate load leaves the key' 'quit' 'KP_5' '+duck'
    $row = Select-String -LiteralPath (Join-Path $data 'quit-settings.ini') -Pattern '^viewsnap_auto_divider'
    Test-Check "a savestate load leaves the client's setting" ([bool]$row)

    $held = Get-LiveValue $second 'hold' 'sensitivity'
    Test-Check 'a viewsnap holds the sensitivity at the quit' ($held -and $held -ne '2.5') "sensitivity is '$held'"
    Test-Check 'a custom action holds it over the viewsnap' ((Get-LiveValue $second 'held_twice' 'sensitivity') -eq '1')
    Test-ConfigValue "the quit writes the player's sensitivity" 'quit' 'sensitivity' '2.5'
    Test-ConfigValue "the quit writes the player's m_yaw" 'quit' 'm_yaw' '0.022'

    $music = Get-LiveValue $second 'loaded' 'snd_musicvolume'
    Test-Check 'a custom action holds the music volume at the quit' ((Get-LiveValue $second 'hold' 'snd_musicvolume') -eq '0.35')
    Test-ConfigValue "the quit writes the player's music volume" 'quit' 'snd_musicvolume' $music
    $row = Select-String -LiteralPath (Join-Path $data 'quit-settings.ini') -Pattern '^viewsnap_hint'
    Test-Check "a custom action's client setting goes back at the quit" (-not $row)

    Test-Check 'no slow walk speed in the config' ((Get-ConfigValue 'quit' 'cl_forwardspeed') -in '', '175')
    Test-Check 'no Fullbright in the config' ((Get-ConfigValue 'quit' 'mat_ambient_light_r') -in '', '0')

    Test-Check "the player's cloud folder is as it was" ($cloud -eq $cloudAfter)
} finally {
    if ($KeepData -or $failures) { Write-Host "user data kept in $data" } else { Remove-Item -LiteralPath $data -Recurse -Force -ErrorAction Continue }
}

if ($failures) { Write-Host "FAIL ($failures)"; exit 1 }
Write-Host 'PASS'
exit 0
