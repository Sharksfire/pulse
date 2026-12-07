param(
    [string]$Target = 'qnxuser@QNX_VM_IP',
    [int]$Reps = 5,
    [int]$Samples = 100000,
    [int]$TimeoutMs = 1000
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent

$configs = @(
    @{ Name = 'unpinned';            Server = '';        Client = '' },
    @{ Name = 'same-cpu(0,0)';       Server = 'on -C 0'; Client = 'on -C 0' },
    @{ Name = 'different-cpus(0,1)'; Server = 'on -C 0'; Client = 'on -C 1' }
)

function Invoke-Target([string]$Command) {
    $out = & wsl.exe -d Ubuntu-24.04 -- ssh -o BatchMode=yes $Target $Command
    if ($LASTEXITCODE -ne 0) { throw "Remote command failed ($LASTEXITCODE): $Command" }
    return $out
}

$runs = @()
foreach ($rep in 1..$Reps) {
    foreach ($c in $configs) {
        Write-Host ("rep {0}/{1}  {2}" -f $rep, $Reps, $c.Name)
        $spid = $null
        try {
            Invoke-Target "($($c.Server) /tmp/pulse --server > /tmp/pulse_server.log 2>&1 < /dev/null &); sleep 1" | Out-Null
            $log = (Invoke-Target 'cat /tmp/pulse_server.log') -join ' '
            if ($log -match 'PID: (\d+) channel: (\d+)') {
                $spid = $matches[1]
                $chid = $matches[2]
            } else {
                throw "Server did not start: $log"
            }
            $json = (Invoke-Target "$($c.Client) /tmp/pulse --client $spid $chid $Samples $TimeoutMs --json") -join "`n"
            $r = $json | ConvertFrom-Json
            $runs += [pscustomobject]@{
                rep = $rep; config = $c.Name; samples = $r.samples
                min_us = $r.min_us; median_us = $r.median_us; p95_us = $r.p95_us
                p99_us = $r.p99_us; max_us = $r.max_us; mean_us = $r.mean_us
            }
        }
        finally {
            if ($spid) { try { Invoke-Target "kill $spid" | Out-Null } catch { } }
        }
    }
}

$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$dir = Join-Path $root "results\bench-$stamp"
New-Item -ItemType Directory -Force $dir | Out-Null

$runs | Export-Csv (Join-Path $dir 'runs.csv') -NoTypeInformation

$summary = $runs | Group-Object config | ForEach-Object {
    $g = $_.Group
    [pscustomobject]@{
        config     = $_.Name
        runs       = $_.Count
        median_min = ($g | Measure-Object -Property median_us -Minimum).Minimum
        median_max = ($g | Measure-Object -Property median_us -Maximum).Maximum
        p95_min    = ($g | Measure-Object -Property p95_us -Minimum).Minimum
        p95_max    = ($g | Measure-Object -Property p95_us -Maximum).Maximum
        p99_max    = ($g | Measure-Object -Property p99_us -Maximum).Maximum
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
    configs            = @($configs | ForEach-Object { $_.Name })
}
[IO.File]::WriteAllText((Join-Path $dir 'meta.json'), ($meta | ConvertTo-Json), (New-Object Text.UTF8Encoding $false))

$summary | Format-Table -AutoSize
"Saved to $dir"