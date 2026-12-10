param(
    [string]$Target = 'qnxuser@192.168.122.242'
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent

# Runs a command on the VM and throws if it fails.
function Invoke-Target([string]$Command) {
    $out = & wsl.exe -d Ubuntu-24.04 -- ssh -o BatchMode=yes $Target $Command
    if ($LASTEXITCODE -ne 0) { throw "Remote command failed ($LASTEXITCODE): $Command" }
    return $out
}

# Runs a command on the VM and returns what it printed and its exit code, even if it failed.
# The commands send their error output to stdout (2>&1) so it is captured here.
function Invoke-Any([string]$Command) {
    $out = & wsl.exe -d Ubuntu-24.04 -- ssh -o BatchMode=yes $Target $Command
    $code = $LASTEXITCODE
    $text = (@($out | Where-Object { $_ -ne $null }) -join ' | ')
    return [pscustomobject]@{ Output = $text; Exit = $code }
}

function Start-Server {
    Invoke-Target '(/tmp/pulse --server > /tmp/pulse_server.log 2>&1 < /dev/null &); sleep 1' | Out-Null
    $log = (Invoke-Target 'cat /tmp/pulse_server.log') -join ' '
    if ($log -match 'PID: (\d+) channel: (\d+)') {
        return [pscustomobject]@{ ServerPid = $matches[1]; Channel = $matches[2] }
    }
    throw "Server did not start: $log"
}

# Stops the server and returns its "Worker ... handled N requests" line(s).
function Stop-Server([string]$ServerPid, [switch]$Unfreeze) {
    $prefix = ''
    if ($Unfreeze) { $prefix = "kill -CONT $ServerPid; sleep 1; " }
    $lines = Invoke-Target "${prefix}kill $ServerPid; sleep 1; cat /tmp/pulse_server.log"
    return (($lines | Where-Object { $_ -match '^Worker' }) -join '; ')
}

$results = @()

function Add-Result([string]$Name, [string]$What, [string]$Command, $Run, $ExpectExit, [string]$Pattern, [string]$ServerReport = '', [string]$ServerPattern = '') {
    $ok = $true
    if ($null -ne $ExpectExit -and $Run.Exit -ne $ExpectExit) { $ok = $false }
    if ($Run.Output -notmatch $Pattern) { $ok = $false }
    if ($ServerPattern -ne '' -and $ServerReport -notmatch $ServerPattern) { $ok = $false }
    $script:results += [pscustomobject]@{
        case          = $Name
        what          = $What
        command       = $Command
        exit_code     = $Run.Exit
        output        = $Run.Output
        server_report = $ServerReport
        expected      = $Pattern
        passed        = $ok
    }
    $label = 'FAIL'
    if ($ok) { $label = 'PASS' }
    Write-Host ("{0}  {1}  (exit {2})  {3}" -f $label, $Name, $Run.Exit, $Run.Output)
}

# 1. A PID that does not exist.
$cmd = '/tmp/pulse --client 99999 1 --count 5 2>&1'
Add-Result 'missing-pid' 'client connects to a PID that does not exist' $cmd (Invoke-Any $cmd) 1 'ConnectAttach: No such process'

# 2. A real server, a channel that does not exist.
$s = Start-Server
try {
    $cmd = "/tmp/pulse --client $($s.ServerPid) 99 --count 5 2>&1"
    Add-Result 'wrong-channel' 'client connects to a channel that does not exist' $cmd (Invoke-Any $cmd) 1 'ConnectAttach: No such process'
} finally { Stop-Server $s.ServerPid | Out-Null }

# 3. A value outside the allowed range.
$cmd = '/tmp/pulse --client 99999 1 --count 5000000 2>&1'
Add-Result 'count-too-large' 'client given --count above the allowed maximum' $cmd (Invoke-Any $cmd) 1 'Value outside allowed range'

# 4. The server is killed while clients are running. The loop runs the client 10 times
# back to back so the kill lands in the middle of one.
$s = Start-Server
try {
    $cmd = "(for i in 1 2 3 4 5 6 7 8 9 10; do /tmp/pulse --client $($s.ServerPid) $($s.Channel) --count 100000 --timeout-ms 1000; done) > /tmp/fault_client.log 2>&1 & sleep 1; kill $($s.ServerPid); sleep 3; tail -n 20 /tmp/fault_client.log"
    $run = Invoke-Any $cmd
    Add-Result 'server-killed' 'server is killed while a client is running' $cmd $run $null 'MsgSend: No such process'
} finally {
    try { Invoke-Target "kill $($s.ServerPid)" | Out-Null } catch { }
}

# 5. The server is frozen (SIGSTOP), so it never answers and the client has to time out.
$s = Start-Server
try {
    Invoke-Target "kill -STOP $($s.ServerPid); sleep 1" | Out-Null
    $cmd = "/tmp/pulse --client $($s.ServerPid) $($s.Channel) --count 5 --timeout-ms 500 2>&1"
    $run = Invoke-Any $cmd
    $report = Stop-Server $s.ServerPid -Unfreeze
    Add-Result 'server-frozen' 'server is frozen with SIGSTOP, client times out' $cmd $run 1 'MsgSend: Connection timed out' $report
} finally {
    try { Invoke-Target "kill -CONT $($s.ServerPid); kill $($s.ServerPid)" | Out-Null } catch { }
}

# 6. Bad messages. The server must refuse each with EINVAL, still answer a good request,
# and count only that good request as handled.
$s = Start-Server
try {
    $cmd = "/tmp/pulse --client $($s.ServerPid) $($s.Channel) --malformed 2>&1"
    $run = Invoke-Any $cmd
    $report = Stop-Server $s.ServerPid
    Add-Result 'malformed' 'client sends messages that are too short, too long and wrongly signed' $cmd $run 0 'wrong signature \(8 bytes\): refused with EINVAL.*Valid request afterwards: answered' $report 'handled 1 requests'
} finally {
    try { Invoke-Target "kill $($s.ServerPid)" | Out-Null } catch { }
}

$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$dir = Join-Path $root "results\faults-$stamp"
New-Item -ItemType Directory -Force $dir | Out-Null
$results | Export-Csv (Join-Path $dir 'faults.csv') -NoTypeInformation

$failed = @($results | Where-Object { -not $_.passed }).Count
$meta = [ordered]@{
    date               = (Get-Date -Format 'o')
    commit             = (git -C $root rev-parse --short HEAD)
    working_tree_dirty = [bool](git -C $root status --porcelain -- . ':(exclude)results')
    target             = $Target
    uname              = ((Invoke-Target 'uname -a') -join ' ')
    pulse_version      = ((Invoke-Target '/tmp/pulse --version') -join ' ')
    cases              = $results.Count
    failed             = $failed
}
[IO.File]::WriteAllText((Join-Path $dir 'meta.json'), ($meta | ConvertTo-Json), (New-Object Text.UTF8Encoding $false))

"Saved to $dir"
if ($failed -gt 0) { throw "$failed case(s) did not match what was expected" }