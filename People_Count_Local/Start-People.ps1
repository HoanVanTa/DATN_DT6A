param([string]$SerialPort = '')
$ErrorActionPreference = 'Stop'
$pythonPath = Join-Path $PSScriptRoot '.venv\Scripts\python.exe'
if (-not (Test-Path -LiteralPath $pythonPath)) {
    py -m venv --system-site-packages (Join-Path $PSScriptRoot '.venv')
    & $pythonPath -m pip install -r (Join-Path $PSScriptRoot 'requirements.txt')
    if ($LASTEXITCODE -ne 0) { throw 'Không cài được thư viện Python.' }
}
$url = 'http://127.0.0.1:8766'
try {
    $existing = Invoke-RestMethod -Uri "$url/api/status" -TimeoutSec 2
    if ($null -ne $existing.edge) { Write-Output "Đang chạy: $url"; exit 0 }
} catch {}
$dataPath = Join-Path $PSScriptRoot 'data'
New-Item -ItemType Directory -Path $dataPath -Force | Out-Null
$serverPath = Join-Path $PSScriptRoot 'people_server.py'
$arguments = @('-u', ('"' + $serverPath + '"'))
if ($SerialPort) {
    if ($SerialPort -notmatch '^COM[0-9]+$') { throw 'Tên cổng COM không hợp lệ.' }
    $arguments += @('--serial-port', $SerialPort)
}
$process = Start-Process -FilePath $pythonPath -ArgumentList $arguments -WorkingDirectory $PSScriptRoot -WindowStyle Hidden -PassThru -RedirectStandardOutput (Join-Path $dataPath 'server.log') -RedirectStandardError (Join-Path $dataPath 'server_error.log')
$process.Id | Set-Content -LiteralPath (Join-Path $dataPath 'server.pid')
Write-Output "Đã khởi động: $url (PID $($process.Id))"
