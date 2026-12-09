param(
    [string]$Target = 'qnxuser@QNX_VM_IP',
    [int]$Reps = 5,
    [int]$Samples = 20000,
    [int]$TimeoutMs = 5000,
    [int[]]$ThreadCounts = @(1, 4),
    [int[]]$ClientCounts = @(1, 2, 4, 8)
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$warmup = 100   # the client sends this many exchanges before it starts measuring

# Nothing is pinned: the server threads and the clients are free to run on any CPU.
function Invoke-Target([string]$Command) {
    $out = & wsl.exe -d Ubuntu-24.04 -- ssh -o BatchMode=yes $Target $Command
    if ($LASTEXITCODE -ne 0) { throw "Remote command failed ($LASTEXITCODE): $Command" }
    return $out
}

$runs = @()
foreach ($rep in 1..$Reps) {
    foreach ($threads in $ThreadCounts) {
        foreach ($n in $ClientCounts) {
            Write-Host ("rep {0}/{1}  server threads {2}  clients {3}" -f $rep, $Reps, $threads, $n)
            $spid = $null
            try {
                Invoke-Target "(/tmp/pulse --server --threads $threads > /tmp/pulse_server.log 2>&1 < /dev/null &); sleep 1" | Out-Null
                $log = (Invoke-Target 'cat /tmp/pulse_server.log') -join ' '
                if ($log -match 'PID: (\d+) channel: (\d+)') {
                    $spid = $matches[1]
                    $chid = $matches[2]
                } else {
                    throw "Server did not start: $log"
                }

                # All clients start together on the VM, and the command waits for every one of them.
                $start = (1..$n | ForEach-Object { "/tmp/pulse --client $spid $chid --count $Samples --timeout-ms $TimeoutMs --json > /tmp/scale_$_.json &" }) -join ' '
                $files = (1..$n | ForEach-Object { "/tmp/scale_$_.json" }) -join ' '
                $out = Invoke-Target "$start wait; cat $files; rm -f $files"
                $lines = @($out | Where-Object { $_ -match '^\{' })
                if ($lines.Count -ne $n) { throw "Expected $n client results, got $($lines.Count)" }

                # Stop the server and add up what its workers say they handled.
                $stopLog = (Invoke-Target "kill $spid; sleep 1; cat /tmp/pulse_server.log") -join "`n"
                $spid = $null
                $handled = 0
                foreach ($m in [regex]::Matches($stopLog, 'handled (\d+) requests')) { $handled += [int]$m.Groups[1].Value }
                $expected = $n * ($Samples + $warmup)
                if ($handled -ne $expected) {
                    Write-Warning "Server handled $handled requests, expected $expected (threads $threads, clients $n)"
                }

                $i = 0
                foreach ($line in $lines) {
                    $i++
                    $r = $line | ConvertFrom-Json
                    $runs += [pscustomobject]@{
                        rep = $rep; threads = $threads; clients = $n; client = $i
                        samples = $r.samples; median_us = $r.median_us; p95_us = $r.p95_us
                        p99_us = $r.p99_us; max_us = $r.max_us; mean_us = $r.mean_us
                        handled = $handled; expected = $expected
                    }
                }
            }
            finally {
                if ($spid) { try { Invoke-Target "kill $spid" | Out-Null } catch { } }
            }
        }
    }
}

$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$dir = Join-Path $root "results\scaling-$stamp"
New-Item -ItemType Directory -Force $dir | Out-Null

$runs | Export-Csv (Join-Path $dir 'runs.csv') -NoTypeInformation

# One row per (server threads, clients). Every client in every rep is one data point.
$summary = $runs | Group-Object -Property { "{0:D3}-{1:D3}" -f $_.threads, $_.clients } | Sort-Object Name | ForEach-Object {
    $g = $_.Group
    [pscustomobject]@{
        threads    = $g[0].threads
        clients    = $g[0].clients
        points     = $g.Count
        median_min = ($g | Measure-Object -Property median_us -Minimum).Minimum
        median_max = ($g | Measure-Object -Property median_us -Maximum).Maximum
        p99_max    = ($g | Measure-Object -Property p99_us -Maximum).Maximum
        mean_max   = ($g | Measure-Object -Property mean_us -Maximum).Maximum
        max_us     = ($g | Measure-Object -Property max_us -Maximum).Maximum
    }
}
$summary | Export-Csv (Join-Path $dir 'summary.csv') -NoTypeInformation

$meta = [ordered]@{
    date               = (Get-Date -Format 'o')
    commit             = (git -C $root rev-parse --short HEAD)
    working_tree_dirty = [bool](git -C $root status --porcelain -- . ':(exclude)results')
    target             = $Target
    uname              = ((Invoke-Target 'uname -a') -join ' ')
    pulse_version      = ((Invoke-Target '/tmp/pulse --version') -join ' ')
    reps               = $Reps
    samples_per_client = $Samples
    timeout_ms         = $TimeoutMs
    server_threads     = @($ThreadCounts)
    client_counts      = @($ClientCounts)
    pinned             = $false
}
[IO.File]::WriteAllText((Join-Path $dir 'meta.json'), ($meta | ConvertTo-Json), (New-Object Text.UTF8Encoding $false))

$summary | Format-Table -AutoSize
"Saved to $dir"
