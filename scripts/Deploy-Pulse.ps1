param([string]$Target = 'QNX_VM_IP')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$linux = (& wsl.exe -d Ubuntu-24.04 -- wslpath -a ($root.Replace('\','/'))).Trim()
if ($LASTEXITCODE -ne 0) { throw 'Path conversion failed' }
& wsl.exe -d Ubuntu-24.04 -- scp "$linux/build/qnx/pulse" "$linux/build/qnx/pulse_tests" "qnxuser@${Target}:/tmp/"
if ($LASTEXITCODE -ne 0) { throw 'Transfer failed' }
