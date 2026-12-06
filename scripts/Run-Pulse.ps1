param([string]$Target = 'QNX_VM_IP')
& wsl.exe -d Ubuntu-24.04 -- ssh "qnxuser@$Target" 'chmod +x /tmp/pulse /tmp/pulse_tests && /tmp/pulse --info && /tmp/pulse_tests'
if ($LASTEXITCODE -ne 0) { throw 'Remote verification failed' }
