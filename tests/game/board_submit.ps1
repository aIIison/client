#!/usr/bin/env pwsh
# Board submission (#937): runs tests/game/board_submit.cfg through scripts/game_test.ps1
# with the client pointed at a fake board on 127.0.0.1 that this script serves. The run's
# own user data links a made-up key (made here, never a real one) and turns the setting on;
# the finished attempt must reach the fake board's current-pb and auto-submit with the key,
# the chamber's id, its score and its demo, and the key must never show in the logs.
# Nothing is sent to the real boards. Exit code 0 when every check holds.
#
#   pwsh tests/game/board_submit.ps1
param(
    [string]$Build = '',
    [string]$Game = ''
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)

$folder = Join-Path ([IO.Path]::GetTempPath()) ('p2sr-test-submit-' + [guid]::NewGuid().ToString('N').Substring(0, 8))
New-Item -ItemType Directory -Force -Path $folder | Out-Null
$requests = Join-Path $folder 'requests.txt'
$probe = [Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback, 0)
$probe.Start()
$port = $probe.LocalEndpoint.Port
$probe.Stop()

# a made-up key in the boards' form, for this run only.
$letters = [char[]]'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789'
$key = -join (1..32 | ForEach-Object { $letters[(Get-Random -Maximum $letters.Length)] })

# the fake board: answers the boards' /api-v2 form posts and writes one line per request.
$stub = Start-Job -ArgumentList $port, $requests -ScriptBlock {
    param($port, $requests)
    $latin = [Text.Encoding]::GetEncoding(28591)
    $listener = [Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback, $port)
    $listener.Start()
    while ($true) {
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

$failures = 0
function Test-Check([string]$name, [bool]$ok, [string]$detail) {
    if ($ok) { Write-Host "ok: $name" } else { Write-Host "FAIL: $name ($detail)"; $script:failures++ }
}

try {
    # the run's own user data: the setting on, the fake board's address, the made-up key.
    $data = Join-Path $folder 'data'
    New-Item -ItemType Directory -Force -Path $data | Out-Null
    $base = "http://127.0.0.1:$port"
    Set-Content -LiteralPath (Join-Path $data 'config.ini') -Value "version = 2`nboard_submit = 1`nboard_submit.test_url = `"$base`"`n" -Encoding ascii -NoNewline
    Set-Content -LiteralPath (Join-Path $data 'board_account.json') -Value "{ `"host`": `"127.0.0.1:$port`", `"key`": `"$key`" }`n" -Encoding ascii -NoNewline

    $arguments = @{ Script = (Join-Path $PSScriptRoot 'board_submit.cfg'); DataFolder = $data; TimeoutSeconds = 300 }
    if ($Build) { $arguments.Build = $Build }
    if ($Game) { $arguments.Game = $Game }
    & (Join-Path $repo 'scripts/game_test.ps1') @arguments | Out-Null
    Test-Check 'the game test passed' ($LASTEXITCODE -eq 0) "exit $LASTEXITCODE"

    $console = Join-Path $data 'logs/console.log'
    $text = if (Test-Path -LiteralPath $console) { Get-Content -LiteralPath $console -Raw } else { '' }
    $lines = @($text -split "`n" | Where-Object { $_ -match '\[p2sr\]\s+board submit' })
    $lines | ForEach-Object { Write-Host "  $($_.Trim())" }
    $sent = if (Test-Path -LiteralPath $requests) { @(Get-Content -LiteralPath $requests | ForEach-Object { $_ | ConvertFrom-Json }) } else { @() }
    $sent | ForEach-Object { Write-Host "  fake board: $($_.path) mapId $($_.mapId) score $($_.score) demo $($_.demo_name) $($_.demo_size) bytes, agent '$($_.agent)'" }

    Test-Check 'the status says it is on and linked' (@($lines | Where-Object { $_ -match 'board submit: on, linked' }).Count -ge 1) ($lines -join ' | ')
    Test-Check 'the finished run was queued' (@($lines | Where-Object { $_ -match 'board submit: Portal Gun \d+\.\d\d queued\s*$' }).Count -eq 1) ($lines -join ' | ')
    Test-Check 'the boards took it' (@($lines | Where-Object { $_ -match 'board submit: Portal Gun \d+\.\d\d submitted' }).Count -eq 1) ($lines -join ' | ')

    $pb = @($sent | Where-Object { $_.path -eq '/api-v2/current-pb' })
    $submit = @($sent | Where-Object { $_.path -eq '/api-v2/auto-submit' })
    Test-Check 'one PB check, then one submission' ($pb.Count -eq 1 -and $submit.Count -eq 1 -and $sent.Count -eq 2) "$($sent.Count) requests"
    Test-Check 'every request carried the key and the chamber' (@($sent | Where-Object { $_.auth_hash -ceq $key -and $_.mapId -eq '47458' }).Count -eq $sent.Count -and $sent.Count -gt 0) 'a request without them'
    Test-Check 'only the client''s User-Agent' (@($sent | Where-Object { $_.agent -notmatch '^P2SR-Client/' }).Count -eq 0) 'another User-Agent'
    if ($submit.Count -eq 1) {
        $run = $submit[0]
        Test-Check 'the score is the run''s time in centiseconds' ([int]$run.score -gt 0 -and [int]$run.score -lt 6000) "score $($run.score)"
        Test-Check 'the demo went with it' ($run.demo_name -match '^sp_a1_intro3_.*\.dem$' -and $run.demo_magic -eq 'HL2DEMO' -and $run.demo_size -gt 1072) "$($run.demo_name), $($run.demo_size) bytes, '$($run.demo_magic)'"
    }

    $queue = Join-Path $data 'board_submit.json'
    Test-Check 'the queue file says submitted' ((Test-Path -LiteralPath $queue) -and (Get-Content -LiteralPath $queue -Raw) -match '"state": "submitted"') 'no submitted entry'
    $logs = (Get-ChildItem -LiteralPath (Join-Path $data 'logs') -File | ForEach-Object { Get-Content -LiteralPath $_.FullName -Raw }) -join "`n"
    $configText = Get-Content -LiteralPath (Join-Path $data 'config.ini') -Raw
    Test-Check 'the key shows in no log and not in config.ini' (-not $logs.Contains($key) -and -not $configText.Contains($key)) 'the key was written out'
} finally {
    Stop-Job -Job $stub -ErrorAction SilentlyContinue
    Remove-Job -Job $stub -Force -ErrorAction SilentlyContinue
    Remove-Item -LiteralPath $folder -Recurse -Force -ErrorAction SilentlyContinue
}

if ($failures) { exit 1 }
Write-Host 'PASS'
exit 0
