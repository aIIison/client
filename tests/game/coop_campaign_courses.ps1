#!/usr/bin/env pwsh
# Solo Co-op's hub with only the first courses finished (docs/re/coop_campaign.md,
# "The finished courses of a running hub"): it reveals the next course, a
# restart then opens it the quick way, and nothing of it reaches the account.
# Three hidden launches through scripts/game_test.ps1:
#
#   A  coop_campaign_courses_saved.cfg, at the menu: what the account has saved
#      of coop. The test ends here, before any coop map, unless there is no
#      match session, both readings are the same and every coop map is finished.
#   B  coop_campaign_courses.cfg: the hub, and its restart. It asks for a match
#      session itself before it starts either.
#   C  A's script once more: what Steam gives back must be the same.
#
# The account is a real one. Run it on the second account first (Linux, with
# -UnfinishedAccount: its maps aren't all finished, so a write would show), and
# on the main one only once that passed. Never beside another test on the same
# account. When a saved value changed: keep the logs, repair nothing.
# Exit code 0 when every check passed.
#
#   pwsh tests/game/coop_campaign_courses.ps1 [-Courses 4] [-UnfinishedAccount]
param(
    [string]$Build = '',
    [string]$Game = '',
    # how many courses count as finished: the hub reveals the one after them.
    [ValidateRange(0, 4)][int]$Courses = 4,
    # an account whose coop maps aren't all finished.
    [switch]$UnfinishedAccount
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$onWindows = ($PSVersionTable.PSEdition -eq 'Desktop') -or $IsWindows
. (Join-Path $repo 'scripts/lib/test_checks.ps1')

$name = 'p2sr-coop-courses-' + [guid]::NewGuid().ToString('N')
$folder = Join-Path ([IO.Path]::GetTempPath()) $name
$failed = $false

# the reveal of each course, in the hub's order, and what it alone does. the hub sends Trigger to several of them at
# once, and the log shows that for a disabled one too, so Trigger alone says nothing.
$reveals = 'relay_reveal_teambuilding', 'relay_reveal_fling', 'relay_reveal_bridge', 'relay_reveal_tbeam', 'relay_reveal_paint'
$next = $Courses + 1
$opened = if ($next -eq 5) { 'panel_5 .*input=SetActive' } else { "track$next-track_door_open_trigger .*input=Enable" }

# the saved coop values: 53 maps, of which nobody finishes the hubs and the credits.
$mapCount = 53
$noFinish = 'mp_coop_lobby_2', 'mp_coop_lobby_3', 'mp_coop_community_hub', 'mp_coop_credits'
$refused = '^Stats and achievements are disabled'

# -- one launch, and its log --

# runs a script; the lines of its console.log, or none when it didn't pass.
function Get-RunLog([string]$Script, [string]$Stage) {
    $arguments = @{ Script = $Script; DataFolder = (Join-Path $folder $Stage); TimeoutSeconds = 600 }
    if ($Build) { $arguments.Build = $Build }
    if ($Game) { $arguments.Game = $Game }
    & (Join-Path $repo 'scripts/game_test.ps1') @arguments 6>&1 | ForEach-Object { Write-Host "$_" }
    $passed = $LASTEXITCODE -eq 0

    Test-Check "${Stage}: the game test ran to its end" $passed "see $(Join-Path $folder $Stage)"
    $console = Join-Path $folder "$Stage/logs/console.log"
    if (-not (Test-Path -LiteralPath $console)) { return }
    Get-Content -LiteralPath $console -Encoding UTF8 | ForEach-Object { $_.TrimEnd() }
}

# the log's lines from a script's "[kind] name" line up to its next one of that kind.
function Get-Part([string[]]$Lines, [string]$Marker) {
    $kind = $Marker.Substring(0, $Marker.IndexOf(']') + 1)
    $inside = $false
    foreach ($line in $Lines) {
        if ($line.StartsWith($kind)) { $inside = $line -eq $Marker } elseif ($inside) { $line }
    }
}

# the saved values printed after a marker, as "<name> <0|1>".
function Get-Saved([string[]]$Lines, [string]$Marker) {
    Get-Part $Lines $Marker | Where-Object { $_ -match '^\[p2sr\] saved (MP\.\S+ [01])$' } | ForEach-Object { $Matches[1] }
}

# whether a reading is the one from before, name by name; what differs otherwise.
function Test-SameSaved([string]$Reading, [string[]]$Before, [string[]]$Now) {
    $same = $Before.Count -gt 0 -and ($Before -join "`n") -ceq ($Now -join "`n")
    $other = @(Compare-Object @($Before) @($Now) -CaseSensitive | ForEach-Object { "$($_.SideIndicator) $($_.InputObject)" })
    Test-Reading "$Reading is what the account had before" $same "$($Now.Count) values$(if ($other) { ': ' + ($other -join ', ') })"
}

# every p2sr_coop_lobby line of a log: no match session of any kind, at any time. the lobby's own "session none" leaves
# out all but the online coop ones.
function Test-NoSession([string]$Stage, [string[]]$Lines, [int]$Readings) {
    $states = @($Lines | Where-Object { $_ -match '^\[p2sr\] coop lobby: ' })
    $clear = @($states | Where-Object { $_ -match 'steam yes,.*; session none, none, .* cheat mark no, maps complete \d+, any match session 0$' })
    Test-Reading "${Stage}: Steam is there, and no match session" (
        $states.Count -eq $Readings -and $clear.Count -eq $Readings
    ) "$($clear.Count) of $Readings readings"
}

# ends the test. the folder stays, as the logs say what happened.
function Stop-Test {
    Write-Host "$(if ($script:failed) { 'FAIL' } else { 'PASS' }) (logs kept in $folder)"
    exit $(if ($script:failed) { 1 } else { 0 })
}

# Steam's local file of each account's statistics: read for its hash alone, which is shown and never checked, as the
# game's hints count in it too.
function Write-StatisticsHash([string]$When) {
    $steams = if ($onWindows) {
        @((Get-ItemProperty -LiteralPath 'HKCU:\Software\Valve\Steam' -Name SteamPath -ErrorAction SilentlyContinue).SteamPath)
    } else {
        @("$HOME/.local/share/Steam", "$HOME/.steam/steam")
    }
    $files = @($steams | Where-Object { $_ } | ForEach-Object {
            Get-ChildItem -Path (Join-Path $_ 'appcache/stats/UserGameStats_*_620.bin') -ErrorAction SilentlyContinue
        })
    foreach ($file in $files) {
        try {
            $hash = (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash.Substring(0, 16)
            Write-Host "Steam's statistics file $When`: $hash, written $($file.LastWriteTime.ToString('s'))"
        } catch {
            Write-Host "Steam's statistics file $When couldn't be read"
        }
    }
}

# -- A: the menu --

New-Item -ItemType Directory -Force -Path $folder | Out-Null
Write-StatisticsHash 'before'
$savedScript = Join-Path $PSScriptRoot 'coop_campaign_courses_saved.cfg'
$menu = @(Get-RunLog $savedScript 'menu')
$before = @(Get-Saved $menu '[saved] menu')

Test-NoSession 'menu' $menu 2
Test-SameSaved 'the second reading' $before @(Get-Saved $menu '[saved] menu again')

$maps = @($before | Where-Object { $_ -match '^MP\.complete\.' })
$courseMaps = @($maps | Where-Object { ($_ -replace '^MP\.complete\.(\S+) .$', '$1') -notin $noFinish })
$finished = @($courseMaps | Where-Object { $_ -match ' 1$' })
Test-Reading 'every coop map has its saved value' (
    $maps.Count -eq $mapCount -and $courseMaps.Count -eq $mapCount - $noFinish.Count
) "$($maps.Count) maps"

# in split screen the game marks every map by itself. on an account with all of them that changes nothing.
if ($UnfinishedAccount) {
    Test-Reading 'the account has maps to finish' ($finished.Count -lt $courseMaps.Count) "$($finished.Count) finished"
} else {
    Test-Reading 'the account has every map' ($finished.Count -eq $courseMaps.Count) "$($finished.Count) finished"
}

foreach ($count in 0..4) {
    $set = "[p2sr] p2sr_debug_finished_courses: $count from the hub's next start on"
    Test-Check "$count finished courses can be set" ($menu -ccontains $set) 'the signature, the hook or the match framework is missing'
}

if ($failed) {
    Write-Host 'stopped before any coop map was loaded'
    Stop-Test
}

# -- B: the hub --

$hubScript = Join-Path $folder 'hub.cfg'
$text = [IO.File]::ReadAllText((Join-Path $PSScriptRoot 'coop_campaign_courses.cfg'))
$text = $text -creplace '(?m)^(p2sr_debug_finished_courses|p2sr_expect_state finished_courses) COUNT', "`$1 $Courses"
[IO.File]::WriteAllText($hubScript, $text, [Text.Encoding]::ASCII)

$hub = @(Get-RunLog $hubScript 'hub')
Test-NoSession 'hub' $hub 4

$written = if ($Courses -eq 0) { 'no course counts' } else { "courses 1 to $Courses count" }
$written = "^\[p2sr\] $written as finished in this hub, tick \d+$"
$fired = '^\[p2sr\] event entity_input target='

# the list goes in once, before the hub's script reads it. what the script then set, as "<counter> <course>".
function Test-HubStart([string]$Part, [string]$Counter) {
    $lines = @(Get-Part $hub "[courses] $Part")
    $sets = @(0..($lines.Count) | Where-Object { $lines[$_] -match $written })
    $opens = @(0..($lines.Count) | Where-Object { $lines[$_] -match 'parameter=OpenHUBAreas\(\)' })
    $inOrder = $sets.Count -eq 1 -and $opens.Count -eq 1 -and $sets[0] -lt $opens[0]
    Test-Reading "${Part}: the courses are set, then the hub opens" $inOrder "$($sets.Count) set, $($opens.Count) opened"

    $counters = @(
        $lines |
            Where-Object { $_ -match "${fired}counter_(choose_course|return_to_hub) .*input=SetValue parameter=(\d+)" } |
            ForEach-Object { "$($Matches[1]) $($Matches[2])" }
    )
    Test-Reading "${Part}: the hub's script chose $Counter" (($counters -join ', ') -eq $Counter) ($counters -join ', ')

    # only a reveal that the script enabled can run. the one of Art Therapy is enabled in every hub.
    $enabled = @(Get-Matches $lines "${fired}(relay_reveal_\w+) .*input=Enable" | ForEach-Object { $_ })
    $enabled = @($enabled | Where-Object { $_ -ne 'relay_reveal_extra' } | Select-Object -Unique)
    $expected = if ($Part -eq 'first') { $reveals[$Courses] } else { '' }
    Test-Reading "${Part}: the reveals it let run" (($enabled -join ', ') -eq $expected) ($enabled -join ', ')
}

Test-HubStart 'first' "choose_course $next"

# the reveal ran: what it does comes after its Trigger.
$lines = @(Get-Part $hub '[courses] first')
$triggers = @(0..($lines.Count) | Where-Object { $lines[$_] -match "${fired}$($reveals[$Courses]) .*input=Trigger" })
$opens = @(0..($lines.Count) | Where-Object { $lines[$_] -match "$fired$opened" })
$ran = $triggers.Count -gt 0 -and $opens.Count -gt 0 -and $triggers[0] -lt $opens[0]
Test-Reading "first: course $next's reveal ran" $ran "$($triggers.Count) triggers, $($opens.Count) opened"

Test-HubStart 'restart' "return_to_hub $next"

# -- what the game tried to save --

# a statistic or taunt names itself in the line before its refusal. an award only leaves the refusal, or the second
# robot's line, so a refusal without a name in front is an award.
$requests = 0
$accepted = @()
$zeros = @()
$awards = @($hub | Where-Object { $_ -match 'write_awards|UpdateAwardsData|set achievement' })

for ($at = 0; $at -lt $hub.Count; ++$at) {
    $named = $at -gt 0 -and $hub[$at - 1] -match 'UpdatePlayerTitleData: '
    if ($hub[$at] -match $refused -and -not $named) { $awards += "a refusal in line $($at + 1)" }
    if ($hub[$at] -notmatch 'UpdatePlayerTitleData: ((?:MP|GAME)\.\S+) = (\S+)') { continue }

    ++$requests
    $value = "$($Matches[1]) = $($Matches[2])"
    if ($Matches[1] -like 'MP.complete.*' -and $Matches[2] -eq '0') { $zeros += $value }
    if ($at + 1 -ge $hub.Count -or $hub[$at + 1] -notmatch $refused) { $accepted += $value }
}

Test-Reading 'the hub asked for no achievement' ($hub.Count -gt 0 -and $awards.Count -eq 0) "$($awards.Count) lines $($awards | Select-Object -First 3)"
Test-Reading 'every statistic was refused' ($hub.Count -gt 0 -and $accepted.Count -eq 0) "$requests asked for, saved: $($accepted -join ', ')"
Test-Reading 'no map was cleared' ($hub.Count -gt 0 -and $zeros.Count -eq 0) ($zeros -join ', ')

# the marks of a level's start aren't even asked for: the client keeps them back, at each of the two starts.
$marks = @($hub | Where-Object { $_ -match 'UpdatePlayerTitleData: MP\.complete\.\S+ = ' })
$kept = @($hub | Where-Object { $_ -match "^\[p2sr\] this level's start saves no finished coop maps \((\d+) kept back\)" })
Test-Reading 'no finished map was sent' ($hub.Count -gt 0 -and $marks.Count -eq 0) "$($marks.Count) lines"
Test-Reading 'both starts kept their marks back' ($kept.Count -eq 2) ($kept -join '; ')

# courses 2 and 3 give a taunt at their reveal, which is refused like the rest.
$taunts = @($hub | Where-Object { $_ -match 'EarnTaunt|mp_earn_taunt|MP\.taunt\.\S+ = ' })
if ($next -in 2, 3) {
    Write-Host "taunts: $($taunts.Count) lines, refused as checked above"
} else {
    Test-Reading 'the hub asked for no taunt' ($hub.Count -gt 0 -and $taunts.Count -eq 0) "$($taunts.Count) lines"
}

foreach ($when in 'before the hub', 'in the hub', 'after the hub') {
    Test-SameSaved "the reading $when" $before @(Get-Saved $hub "[saved] $when")
}

# -- C: a new launch, with what Steam gives back --

$again = @(Get-RunLog $savedScript 'again')
Test-NoSession 'again' $again 2
Test-SameSaved 'the reading of a new launch' $before @(Get-Saved $again '[saved] menu again')
Write-StatisticsHash 'after'
Stop-Test
