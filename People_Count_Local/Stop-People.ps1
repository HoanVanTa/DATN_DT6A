$pidPath = Join-Path $PSScriptRoot 'data\server.pid'
if (-not (Test-Path -LiteralPath $pidPath)) { Write-Output 'Không có PID máy chủ.'; exit 0 }
$serverProcessId = [int](Get-Content -LiteralPath $pidPath)
$process = Get-CimInstance Win32_Process -Filter "ProcessId = $serverProcessId"
$expectedPath = Join-Path $PSScriptRoot 'people_server.py'
if ($process -and $process.CommandLine.Contains($expectedPath)) {
    Stop-Process -Id $serverProcessId
    Write-Output 'Đã dừng máy chủ đếm người.'
}
