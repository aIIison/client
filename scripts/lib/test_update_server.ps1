# The release list and optional package for the two update game tests. Only the files in
# the test's release folder are offered. The request log includes the headers.
function Start-TestReleaseServer([string]$Folder, [string]$Version, [switch]$Prerelease) {
    $job = Start-Job -ArgumentList $Folder, $Version, $Prerelease.IsPresent -ScriptBlock {
        param($folder, $version, $prerelease)
        $ErrorActionPreference = 'Stop'
        $requests = Join-Path $folder 'requests.txt'
        $listener = [Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback, 0)
        $listener.Start()
        try {
            $origin = "http://127.0.0.1:$($listener.LocalEndpoint.Port)"
            $files = @{}
            $release = Join-Path $folder 'release'
            $assets = @(
                if (Test-Path -LiteralPath $release) {
                    foreach ($file in Get-ChildItem -LiteralPath $release -File) {
                        $path = "/download/$($file.Name)"
                        $files[$path] = $file.FullName
                        @{ name = $file.Name; browser_download_url = "$origin$path" }
                    }
                }
            )
            $entry = @{
                tag_name = "v$version"
                draft = $false
                prerelease = $prerelease
                html_url = "https://github.com/aIIison/client/releases/tag/v$version"
                assets = $assets
            }
            $list = ConvertTo-Json -InputObject @($entry) -Depth 4 -Compress
            Write-Output "$origin/releases"

            while ($true) {
                # Stop-Job can't interrupt a blocking AcceptTcpClient on an idle server.
                if (-not $listener.Pending()) { Start-Sleep -Milliseconds 50; continue }
                $client = $listener.AcceptTcpClient()
                try {
                    $client.ReceiveTimeout = 5000
                    $stream = $client.GetStream()
                    $reader = [IO.StreamReader]::new($stream)
                    $head = @()
                    while (($line = $reader.ReadLine())) { $head += $line }
                    Add-Content -LiteralPath $requests -Value $head

                    $path = ($head[0] -split ' ')[1]
                    $status = '200 OK'
                    if ($path -like '/releases*') {
                        $body = [Text.Encoding]::UTF8.GetBytes($list)
                    } elseif ($files.ContainsKey($path)) {
                        $body = [IO.File]::ReadAllBytes($files[$path])
                    } else {
                        $status = '404 Not Found'
                        $body = [byte[]]@()
                    }
                    $answer = [Text.Encoding]::ASCII.GetBytes(
                        "HTTP/1.1 $status`r`nContent-Length: $($body.Length)`r`nConnection: close`r`n`r`n"
                    )
                    $stream.Write($answer, 0, $answer.Length)
                    $stream.Write($body, 0, $body.Length)
                } finally {
                    $client.Close()
                }
            }
        } finally {
            $listener.Stop()
        }
    }

    # Use the port the listener actually bound, once it is ready to answer.
    $deadline = (Get-Date).AddSeconds(15)
    while ((Get-Date) -lt $deadline -and $job.State -in 'NotStarted', 'Running') {
        $url = Receive-Job -Job $job
        if ($url) { return @{ Job = $job; Url = $url } }
        Start-Sleep -Milliseconds 50
    }
    Remove-Job -Job $job -Force
    throw 'The test release server did not start.'
}
