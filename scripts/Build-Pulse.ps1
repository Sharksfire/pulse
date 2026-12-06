$ErrorActionPreference = 'Stop'
& "$PSScriptRoot\build.cmd"
if ($LASTEXITCODE -ne 0) { throw 'Build failed' }
