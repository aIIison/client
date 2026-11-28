# The game's net console (-netconport / -netconpassword): plain text over TCP,
# open from the main menu on, unlike RCON, which only listens while a server
# runs. Dot-source it: . (Join-Path $PSScriptRoot 'lib/netcon.ps1')
# Ported from p2boost's scripts/bench.ps1. Works in Windows PowerShell 5.1 and
# PowerShell 7.

$script:netconClient = $null
$script:netconStream = $null
$script:netconText = [Text.StringBuilder]::new()
$script:netconMarker = 0

# connects and logs in, retrying until the listener opens. -Running is a
# script block that says whether the game is still alive.
function Connect-Netcon {
    param(
        [Parameter(Mandatory)][int]$Port,
        [Parameter(Mandatory)][string]$Password,
        [scriptblock]$Running = { $true },
        [int]$TimeoutSeconds = 180
    )
    $deadline = (Get-Date).AddSeconds($TimeoutSeconds)
    $script:netconText = [Text.StringBuilder]::new()
    while (-not $script:netconClient) {
        if (-not (& $Running)) {
            throw 'Portal 2 exited during startup.'
        }
        if ((Get-Date) -gt $deadline) {
            throw 'The net console never started listening.'
        }
        try {
            $script:netconClient = [Net.Sockets.TcpClient]::new('127.0.0.1', $Port)
        } catch {
            [Threading.Thread]::Sleep(1000)
        }
    }
    $script:netconStream = $script:netconClient.GetStream()
    $bytes = [Text.Encoding]::ASCII.GetBytes("PASS $Password`n")
    $script:netconStream.Write($bytes, 0, $bytes.Length)
}

function Disconnect-Netcon {
    if ($script:netconClient) {
        $script:netconClient.Dispose()
    }
    $script:netconClient = $null
    $script:netconStream = $null
}

function Read-NetconText {
    $buffer = New-Object byte[] 65536
    while ($script:netconStream.DataAvailable) {
        $count = $script:netconStream.Read($buffer, 0, $buffer.Length)
        if ($count -le 0) {
            break
        }
        [void]$script:netconText.Append([Text.Encoding]::ASCII.GetString($buffer, 0, $count))
    }
}

# sends commands followed by a unique echo and returns the console text
# printed until that echo arrives, so each call observes exactly its own output.
function Invoke-Game([string[]]$Commands, [int]$TimeoutSeconds = 10) {
    ++$script:netconMarker
    $token = "p2bench_mark_$script:netconMarker"
    Read-NetconText
    $start = $script:netconText.Length
    foreach ($command in @($Commands) + "echo $token") {
        $bytes = [Text.Encoding]::ASCII.GetBytes("$command`n")
        $script:netconStream.Write($bytes, 0, $bytes.Length)
    }
    $deadline = (Get-Date).AddSeconds($TimeoutSeconds)
    while ((Get-Date) -lt $deadline) {
        Read-NetconText
        $text = $script:netconText.ToString($start, $script:netconText.Length - $start)
        $index = $text.IndexOf($token)
        if ($index -ge 0) {
            return $text.Substring(0, $index)
        }
        [Threading.Thread]::Sleep(20)
    }
    throw "Timed out waiting for the game to run: $($Commands -join '; ')"
}

# sends commands without waiting for an answer, e.g. quit.
function Send-Game([string[]]$Commands) {
    foreach ($command in $Commands) {
        $bytes = [Text.Encoding]::ASCII.GetBytes("$command`n")
        $script:netconStream.Write($bytes, 0, $bytes.Length)
    }
}

function Read-Cvar([string]$Name) {
    $text = Invoke-Game @($Name)
    $match = [regex]::Match($text, '"' + [regex]::Escape($Name) + '" = "([^"]*)"')
    if (-not $match.Success) {
        throw "Could not read $Name from: $text"
    }
    return $match.Groups[1].Value
}

# the console says so when a command doesn't exist.
function Test-GameCommand([string]$Name) {
    $text = Invoke-Game @($Name)
    return $text -notmatch ('Unknown command "?' + [regex]::Escape($Name))
}
