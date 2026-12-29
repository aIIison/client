#!/usr/bin/env pwsh
# The boards account and submitting a run, hidden, against a fake board on 127.0.0.1. Nothing reaches the real boards.
# Exit code 0 when every check holds.
#
#   pwsh tests/game/board_submit.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

# How it works:
# board_submit.cfg runs through scripts/game_test.ps1, with the client pointed at a fake board that this script serves
# (board_submit.test_url, which counts in test mode only, and only for this computer). In test mode the client opens no
# browser, and takes the run's own folder for the game's and for Downloads: SAR's key file waits in game/portal2, and a
# second job puts the boards' key file into downloads/ once Link account was pressed. Both keys are made up here.
# The account must be linked from both, the finished attempt must reach current-pb and auto-submit with the key, the
# chamber's id, its score and its demo, and no key may show in the logs, the settings or the queue.

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)

. (Join-Path $repo 'scripts/lib/test_settings.ps1')

$folder = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-submit-' + [guid]::NewGuid().ToString('N').Substring(0, 8))
New-Item -ItemType Directory -Force -Path $folder | Out-Null
$requests = Join-Path $folder 'requests.txt'
$probe = [Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback, 0)
$probe.Start()
$port = $probe.LocalEndpoint.Port
$probe.Stop()

# two made-up keys in the boards' form, for this run only: SAR's, and the one the player makes.
$letters = [char[]]'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789'
$sarKey, $key = 1..2 | ForEach-Object { -join (1..32 | ForEach-Object { $letters[(Get-Random -Maximum $letters.Length)] }) }

# where the client keeps the run's data.
$data = Join-Path $folder 'data'
$console = Join-Path $data 'logs/console.log'

# the fake board: answers the boards' /api-v2 form posts and writes one line per request.
$stub = Start-Job -ArgumentList $port, $requests -ScriptBlock {
    param($port, $requests)
    $latin = [Text.Encoding]::GetEncoding(28591)
    $listener = [Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback, $port)
    $listener.Start()
    while ($true) {
        # Stop-Job can't interrupt a blocking AcceptTcpClient on an idle server.
        if (-not $listener.Pending()) { Start-Sleep -Milliseconds 50; continue }
        $client = $listener.AcceptTcpClient()
        $stream = $client.GetStream()
        $stream.ReadTimeout = 10000
        # the head, byte by byte up to the blank line, then the body by its length.
        $head = [IO.MemoryStream]::new()
        $tail = 0
        while ($tail -ne 0x0D0A0D0A) {
            $byte = $stream.ReadByte()
            if ($byte -lt 0) { break }
            $head.WriteByte([byte]$byte)
            $tail = ($tail -shl 8) -bor $byte
        }
        $headText = $latin.GetString($head.ToArray())
        $declared = [regex]::Match($headText, '(?mi)^Content-Length:\s*(\d+)')
        $length = if ($declared.Success) { [int]$declared.Groups[1].Value } else { 0 }
        $body = New-Object byte[] $length
        $read = 0
        while ($read -lt $length) {
            $got = $stream.Read($body, $read, $length - $read)
            if ($got -le 0) { break }
            $read += $got
        }
        $bodyText = $latin.GetString($body, 0, $read)

        $path = [regex]::Match($headText, '^(\S+) (\S+)').Groups[2].Value
        $boundary = [regex]::Match($headText, '(?mi)^Content-Type:\s*multipart/form-data;\s*boundary=(\S+)').Groups[1].Value
        $fields = @{}
        $file = ''
        $fileName = ''
        if ($boundary) {
            foreach ($part in ($bodyText -split [regex]::Escape("--$boundary"))) {
                $name = [regex]::Match($part, 'name="([^"]+)"').Groups[1].Value
                if (-not $name) { continue }
                $at = $part.IndexOf("`r`n`r`n")
                $value = $part.Substring($at + 4)
                if ($value.EndsWith("`r`n")) { $value = $value.Substring(0, $value.Length - 2) }
                $named = [regex]::Match($part, 'filename="([^"]+)"')
                if ($named.Success) { $fileName = $named.Groups[1].Value; $file = $value } else { $fields[$name] = $value }
            }
        }
        $record = [ordered]@{
            path = $path
            agent = [regex]::Match($headText, '(?mi)^User-Agent:\s*(.*)\r$').Groups[1].Value
            auth_hash = $fields['auth_hash']
            mapId = $fields['mapId']
            score = $fields['score']
            demo_name = $fileName
            demo_size = $file.Length
            demo_magic = if ($file.Length -ge 7) { $file.Substring(0, 7) } else { '' }
        }
        Add-Content -LiteralPath $requests -Value ($record | ConvertTo-Json -Compress)

        $answer = switch -Wildcard ($path) {
            '*/api-v2/validate-user' { '{"userId": "76561190000000001"}' }
            '*/api-v2/current-pb' { '{}' }
            '*/api-v2/auto-submit' { '{"id": 1, "score": "' + $fields['score'] + '"}' }
            default { '' }
        }
        $status = if ($answer) { '200 OK' } else { '404 Not Found' }
        $bytes = [Text.Encoding]::UTF8.GetBytes($answer)
        $headBytes = [Text.Encoding]::ASCII.GetBytes("HTTP/1.1 $status`r`nContent-Type: application/json`r`nContent-Length: $($bytes.Length)`r`nConnection: close`r`n`r`n")
        $stream.Write($headBytes, 0, $headBytes.Length)
        $stream.Write($bytes, 0, $bytes.Length)
        $stream.Flush()
        $client.Close()
    }
}

# the player: makes a key on the page and presses its Download button.
$download = Start-Job -ArgumentList $data, "127.0.0.1:$port`n$key`n" -ScriptBlock {
    param($data, $keyFile)
    # the client's own log, which it writes line by line. the game's comes after the run.
    while (-not (Select-String -Path (Join-Path $data 'logs/*.log') -SimpleMatch 'test: p2sr_test_board_account 1' -Quiet -ErrorAction SilentlyContinue)) {
        Start-Sleep -Milliseconds 200
    }
    Start-Sleep -Seconds 1
    [IO.File]::WriteAllText((Join-Path $data 'downloads/autosubmit_beta.key'), $keyFile)
}

$failures = 0
function Test-Check([string]$name, [bool]$ok, [string]$detail) {
    if ($ok) { Write-Host "ok: $name" } else { Write-Host "FAIL: $name ($detail)"; $script:failures++ }
}

try {
    # submitting on, the fake board's address, SAR's key file, and an old key file in Downloads that isn't to be taken.
    Write-TestSettings $data "console_details = 1`nboard_submit = 1`nboard_submit.test_url = `"http://127.0.0.1:$port`"`n"
    New-Item -ItemType Directory -Force -Path (Join-Path $data 'game/portal2'), (Join-Path $data 'downloads') | Out-Null
    [IO.File]::WriteAllText((Join-Path $data 'game/portal2/autosubmit_beta.key'), "127.0.0.1:$port`n$sarKey`n")
    [IO.File]::WriteAllText((Join-Path $data 'downloads/autosubmit_beta (1).key'), "127.0.0.1:$port`nOldKey0123456789`n")

    $arguments = @{ Script = (Join-Path $PSScriptRoot 'board_submit.cfg'); DataFolder = $data; TimeoutSeconds = 300 }
    if ($Build) { $arguments.Build = $Build }
    if ($Game) { $arguments.Game = $Game }
    & (Join-Path $repo 'scripts/game_test.ps1') @arguments | Out-Null
    Test-Check 'the game test passed' ($LASTEXITCODE -eq 0) "exit $LASTEXITCODE"

    $text = if (Test-Path -LiteralPath $console) { Get-Content -LiteralPath $console -Raw } else { '' }
    $lines = @($text -split "`n" | Where-Object { $_ -match '\[p2sr\]\s+board submit' })
    $lines | ForEach-Object { Write-Host "  $($_.Trim())" }
    $sent = if (Test-Path -LiteralPath $requests) { @(Get-Content -LiteralPath $requests | ForEach-Object { $_ | ConvertFrom-Json }) } else { @() }
    $sent | ForEach-Object { Write-Host "  fake board: $($_.path) mapId $($_.mapId) score $($_.score) demo $($_.demo_name) $($_.demo_size) bytes, agent '$($_.agent)'" }

    # the account, by the status after each press.
    $states = @($lines | Where-Object { $_ -match 'board submit: on, (.+), \d+ waiting' } | ForEach-Object { $Matches[1] })
    Test-Check 'linked with SAR''s key, unlinked, then linked with the downloaded one' (
        ($states -join ' | ') -eq 'not linked | linked | not linked | waiting for a key | linked | linked'
    ) ($states -join ' | ')
    Test-Check 'the first press was Use SAR''s key' ($text -match 'pressed "Use SAR''s key"') ($lines -join ' | ')

    # the run.
    Test-Check 'the finished run was queued' (@($lines | Where-Object { $_ -match 'board submit: Portal Gun \d+\.\d\d queued\s*$' }).Count -eq 1) ($lines -join ' | ')
    Test-Check 'the boards took it' (@($lines | Where-Object { $_ -match 'board submit: Portal Gun \d+\.\d\d submitted' }).Count -eq 1) ($lines -join ' | ')

    # what the boards were sent, and in which order.
    $order = ($sent | ForEach-Object { "$($_.path -replace '^/api-v2/')$(if ($_.auth_hash -ceq $key) { ' new' } elseif ($_.auth_hash -ceq $sarKey) { ' sar' })" }) -join ', '
    Test-Check 'each key once, one PB check, one submission' ($order -eq 'validate-user sar, validate-user new, current-pb new, auto-submit new') $order
    Test-Check 'the chamber''s id' (@($sent | Where-Object { $_.path -notlike '*validate-user' -and $_.mapId -ne '47458' }).Count -eq 0) 'another chamber'
    Test-Check 'only the client''s User-Agent' (@($sent | Where-Object { $_.agent -notmatch '^P2SR-Client/' }).Count -eq 0) 'another User-Agent'

    $submit = @($sent | Where-Object { $_.path -eq '/api-v2/auto-submit' })
    if ($submit.Count -eq 1) {
        $run = $submit[0]
        Test-Check 'the score is the run''s time in centiseconds' ([int]$run.score -gt 0 -and [int]$run.score -lt 6000) "score $($run.score)"
        Test-Check 'the demo went with it' ($run.demo_name -match '^sp_a1_intro3_.*\.dem$' -and $run.demo_magic -eq 'HL2DEMO' -and $run.demo_size -gt 1072) "$($run.demo_name), $($run.demo_size) bytes, '$($run.demo_magic)'"
    }

    # what is on the disk: the account's file has the key, and nothing else does. SAR's file and Downloads stay.
    $queue = Join-Path $data 'board_submit.json'
    Test-Check 'the queue file says submitted' ((Test-Path -LiteralPath $queue) -and (Get-Content -LiteralPath $queue -Raw) -match '"state":\s*"submitted"') 'no submitted entry'
    $holders = @(
        Get-ChildItem -LiteralPath $data -Recurse -File |
            Where-Object { Select-String -LiteralPath $_.FullName -SimpleMatch -CaseSensitive -Pattern $key, $sarKey -Quiet } |
            ForEach-Object { $_.FullName.Substring($data.Length + 1).Replace('\', '/') } | Sort-Object
    ) -join ', '
    Test-Check 'the keys are in the key files and nowhere else' ($holders -eq 'board_account.json, downloads/autosubmit_beta.key, game/portal2/autosubmit_beta.key') $holders
} finally {
    Stop-Job -Job $stub, $download -ErrorAction SilentlyContinue
    Remove-Job -Job $stub, $download -Force -ErrorAction SilentlyContinue
    Remove-Item -LiteralPath $folder -Recurse -Force -ErrorAction SilentlyContinue
}

if ($failures) { exit 1 }
Write-Host 'PASS'
exit 0
