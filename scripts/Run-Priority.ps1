param(
    [string]$Target = 'qnxuser@QNX_VM_IP',
    [int]$Reps = 5,
    [int]$Samples = 100000,
    [int]$TimeoutMs = 1000,
    [int]$ServerPriority = 10,
    [int]$HogPriority = 20,
    [int]$ClientPriority = 30,
    [int]$HogBusyMs = 9,
    [int]$HogIdleMs = 1
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent

# The server, the hog and the client all run on CPU 0, so they compete for one processor.
# Fixed = the server's channel does not take on the client's priority.
$scenarios = @(
    @{ Name = 'baseline';           Fixed = $false; Hog = $false },
    @{ Name = 'fixed-no-hog';       Fixed = $true;  Hog = $false },
    @{ Name = 'hog-inherit';        Fixed = $false; Hog = $true },
    @{ Name = 'hog-fixed-priority'; Fixed = $true;  Hog = $true }
)

function Invoke-Target([string]$Command) {
    $out = & wsl.exe -d Ubuntu-24.04 -- ssh -o BatchMode=yes $Target $Command
    if ($LASTEXITCODE -ne 0) { throw "Remote command failed ($LASTEXITCODE): $Command" }
    return $out
}

$runs = @()
foreach ($rep in 1..$Reps) {
    foreach ($s in $scenarios) {
        Write-Host ("rep {0}/{1}  {2}" -f $rep, $Reps, $s.Name)
        $spid = $null
        $hpid = $null
        try {
            $fixedFlag = ''
            if ($s.Fixed) { $fixedFlag = '--fixed-priority' }

            Invoke-Target "(on -C 0 /tmp/pulse --server --priority $ServerPriority $fixedFlag > /tmp/pulse_server.log 2>&1 < /dev/null &); sleep 1" | Out-Null
            $log = (Invoke-Target 'cat /tmp/pulse_server.log') -join ' '
            if ($log -match 'PID: (\d+) channel: (\d+)') {
                $spid = $matches[1]
                $chid = $matches[2]
            } else {
                throw "Server did not start: $log"
            }

            if ($s.Hog) {
                Invoke-Target "(on -C 0 /tmp/pulse --hog --priority $HogPriority --seconds 300 --busy-ms $HogBusyMs --idle-ms $HogIdleMs > /tmp/pulse_hog.log 2>&1 < /dev/null &); sleep 1" | Out-Null
                $hlog = (Invoke-Target 'cat /tmp/pulse_hog.log') -join ' '
                if ($hlog -match 'Hog PID: (\d+)') {
                    $hpid = $matches[1]
                } else {
                    throw "Hog did not start: $hlog"
                }
            }

            $json = (Invoke-Target "on -C 0 /tmp/pulse --client $spid $chid --count $Samples --timeout-ms $TimeoutMs --priority $ClientPriority --json") -join "`n"
            $r = $json | ConvertFrom-Json
            $runs += [pscustomobject]@{
                rep = $rep; scenario = $s.Name; samples = $r.samples
                min_us = $r.min_us; median_us = $r.median_us; p95_us = $r.p95_us
                p99_us = $r.p99_us; max_us = $r.max_us; mean_us = $r.mean_us
            }
        }
        finally {
            if ($hpid) { try { Invoke-Target "kill $hpid" | Out-Null } catch { } }
            if ($spid) { try { Invoke-Target "kill $spid" | Out-Null } catch { } }
        }
    }
}

$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$dir = Join-Path $root "results\priority-$stamp"
New-Item -ItemType Directory -Force $dir | Out-Null

$runs | Export-Csv (Join-Path $dir 'runs.csv') -NoTypeInformation

$summary = $runs | Group-Object scenario | ForEach-Object {
    $g = $_.Group
    [pscustomobject]@{
        scenario   = $_.Name
        runs       = $_.Count
        median_min = ($g | Measure-Object -Property median_us -Minimum).Minimum
        median_max = ($g | Measure-Object -Property median_us -Maximum).Maximum
        p95_max    = ($g | Measure-Object -Property p95_us -Maximum).Maximum
        p99_max    = ($g | Measure-Object -Property p99_us -Maximum).Maximum
        mean_min   = ($g | Measure-Object -Property mean_us -Minimum).Minimum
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
    samples_per_run    = $Samples
    timeout_ms         = $TimeoutMs
    server_priority    = $ServerPriority
    hog_priority       = $HogPriority
    client_priority    = $ClientPriority
    hog_busy_ms        = $HogBusyMs
    hog_idle_ms        = $HogIdleMs
    cpu                = 0
    scenarios          = @($scenarios | ForEach-Object { $_.Name })
}
[IO.File]::WriteAllText((Join-Path $dir 'meta.json'), ($meta | ConvertTo-Json), (New-Object Text.UTF8Encoding $false))

$summary | Format-Table -AutoSize
"Saved to $dir"