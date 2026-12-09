$ErrorActionPreference = 'Stop'
$taskPidPath = Join-Path $PSScriptRoot 'data\server.pid'
if (-not (Test-Path -LiteralPath $taskPidPath)) {
    Write-Host 'AC Chat Local is not running.'
    exit 0
}
$taskProcessId = [int](Get-Content -LiteralPath $taskPidPath -Raw)
$taskProcess = Get-CimInstance Win32_Process -Filter "ProcessId=$taskProcessId"
$taskAppPath = Join-Path $PSScriptRoot 'app.py'
if ($null -eq $taskProcess) {
    Write-Host 'AC Chat Local has already stopped.'
    exit 0
}
$taskAbsoluteMatch = ([string]$taskProcess.CommandLine).Replace('/', '\').Contains($taskAppPath)
$taskRelativeMatch = $taskProcess.CommandLine -match '\s"?app\.py"?(?:\s+--port\s+\d+)?\s*$'
$taskPidAge = [Math]::Abs(((Get-Item -LiteralPath $taskPidPath).LastWriteTimeUtc - $taskProcess.CreationDate.ToUniversalTime()).TotalSeconds)
$taskOwnsLocalListener = @(Get-NetTCPConnection -OwningProcess $taskProcessId -State Listen -ErrorAction SilentlyContinue | Where-Object LocalAddress -eq '127.0.0.1').Count -gt 0
$taskAllowed = $taskAbsoluteMatch -or ($taskRelativeMatch -and ($taskPidAge -lt 15) -and $taskOwnsLocalListener)
if (-not $taskAllowed) {
    throw 'PID does not belong to this AC Chat app. No process was stopped.'
}
Stop-Process -Id $taskProcessId
Write-Host 'Stopped AC Chat Local.'
