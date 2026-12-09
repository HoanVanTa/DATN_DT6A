param([switch]$PrepareOnly, [switch]$Both)
$ErrorActionPreference='Stop'
Set-Location -LiteralPath $PSScriptRoot

# On Windows the Python venv launcher hands the listening socket to base Python.
$launchPython = Join-Path $PSScriptRoot '..\People_Count_Local\.venv\Scripts\python.exe'
if (!(Test-Path -LiteralPath $launchPython -PathType Leaf)) {
  $launchPython = (Get-Command python -CommandType Application -ErrorAction Stop | Select-Object -First 1).Source
}
$runtimeOutput=& $launchPython -c 'import sys; print(sys._base_executable)'
if($LASTEXITCODE -ne 0) {throw 'Khong tim duoc Python. Kiem tra lenh python trong terminal.'}
$runtimePath=([string]($runtimeOutput | Select-Object -Last 1)).Trim()
if(!(Test-Path -LiteralPath $runtimePath -PathType Leaf)) {throw 'Duong dan Python khong hop le.'}

$addresses=@(Get-NetIPConfiguration | Where-Object {$_.IPv4DefaultGateway} | ForEach-Object {
  $interfaceName=$_.InterfaceAlias
  foreach($entry in $_.IPv4Address) {
    if($entry.IPAddress -match '^(10\.|192\.168\.|172\.(1[6-9]|2[0-9]|3[01])\.)') {
      [pscustomobject]@{Address=$entry.IPAddress;Interface=$interfaceName}
    }
  }
})
if(!$addresses.Count) {throw 'Hay ket noi may tinh voi Wi-Fi hoac mang LAN truoc.'}
if($addresses.Count -gt 1) {
  for($index=0;$index -lt $addresses.Count;$index++) {Write-Host ("{0}. {1} - {2}" -f ($index+1),$addresses[$index].Interface,$addresses[$index].Address)}
  $choice=Read-Host 'Chon so cua mang dang dung cung dien thoai'
  $selected=0
  if(![int]::TryParse($choice,[ref]$selected) -or $selected -lt 1 -or $selected -gt $addresses.Count) {throw 'Lua chon mang khong hop le.'}
  $address=$addresses[$selected-1].Address
} else {$address=$addresses[0].Address}

$tlsDirectory=Join-Path $PSScriptRoot 'data\tls'
$tlsCert=Join-Path $tlsDirectory 'cert.pem'
$tlsKey=Join-Path $tlsDirectory 'key.pem'
$publicCA = $null
$manualCert = Test-Path -LiteralPath $tlsCert -PathType Leaf
$manualKey = Test-Path -LiteralPath $tlsKey -PathType Leaf
if (!$manualCert -or !$manualKey) {
  if (!$Both -or $manualCert -or $manualKey) {
    throw 'Can du ca chung chi HTTPS va khoa rieng. Xem docs/KET_NOI_DIEN_THOAI_VA_WIFI.md.'
  }
  $lanTls = & (Join-Path $PSScriptRoot 'LAN_TLS.ps1') -Address $address
  $tlsCert = $lanTls.Certificate
  $tlsKey = $lanTls.Key
  $publicCA = $lanTls.PublicCA
}

# One authenticated TCP service, reachable only from local subnets. Keep all
# existing firewall rules, including any blocks for other Python executables.
$ruleName='SmartIR-Phone-Web-8002'
$rule=Get-NetFirewallRule -Name $ruleName -ErrorAction SilentlyContinue
$isAdmin=([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
$needsRule=!$rule
if($rule) {
  $filter=$rule | Get-NetFirewallApplicationFilter
  $needsRule=$filter.Program -ne $runtimePath -or $rule.Enabled -ne 'True'
}
if($needsRule) {
  if(!$isAdmin) {throw 'Lan dau, bam chuot phai MO_CHAT_DIEN_THOAI.cmd > Run as administrator de cho phep cong 8002 trong mang noi bo.'}
  if($rule) {
    $rule | Set-NetFirewallRule -Enabled True -Direction Inbound -Action Allow -Profile Any -Protocol TCP -LocalPort 8002 -Program $runtimePath -RemoteAddress LocalSubnet -LocalAddress @('10.0.0.0/8','172.16.0.0/12','192.168.0.0/16') | Out-Null
  } else {
    New-NetFirewallRule -Name $ruleName -DisplayName 'SmartIR phone web - LAN TCP 8002' -Enabled True -Direction Inbound -Action Allow -Profile Any -Protocol TCP -LocalPort 8002 -Program $runtimePath -RemoteAddress LocalSubnet -LocalAddress @('10.0.0.0/8','172.16.0.0/12','192.168.0.0/16') | Out-Null
  }
}
$extraArgs = @()
$ports = @(8002)
if ($Both) {
  $ports += 8000
  $extraArgs += @('--local-port', '8000')
  Write-Host 'May tinh: http://127.0.0.1:8000'
}
Write-Host ("Qua Wi-Fi: https://{0}:8002" -f $address)
if ($publicCA) { Write-Host ("Lan dau, cai chung chi nay tren dien thoai: {0}" -f $publicCA) }
Write-Host 'Dang nhap bang tai khoan Smart Room. Nhan Ctrl+C de dung web.'
if ($PrepareOnly) { return }
$listeners = @(Get-NetTCPConnection -State Listen -LocalPort $ports -ErrorAction SilentlyContinue)
$pidPath = Join-Path $PSScriptRoot 'data\server.pid'
$owner = 0
if (Test-Path -LiteralPath $pidPath -PathType Leaf) {
  $null = [int]::TryParse((Get-Content -LiteralPath $pidPath -Raw).Trim(), [ref]$owner)
}
if ($listeners.Count) {
  $foreign = @($listeners | Where-Object { $_.OwningProcess -ne $owner })
  if ($foreign.Count) {
    $details = ($foreign | ForEach-Object { "{0}:{1} (PID {2})" -f $_.LocalAddress,$_.LocalPort,$_.OwningProcess }) -join ', '
    throw "Cong Smart Room dang duoc chuong trinh khac su dung. $details"
  }
  $lanListener = $listeners | Where-Object { $_.LocalPort -eq 8002 -and $_.LocalAddress -eq $address }
  $localListener = $listeners | Where-Object { $_.LocalPort -eq 8000 -and $_.LocalAddress -eq '127.0.0.1' }
  if ($lanListener -and (!$Both -or $localListener)) {
    Write-Host 'Smart Room dang chay. Mo dia chi da in o tren.'
    return
  }
  Write-Host 'Dang mo lai phien Smart Room cu de cap nhat dia chi truy cap.'
  & (Join-Path $PSScriptRoot 'DUNG_CHATBOT.ps1')
  Wait-Process -Id $owner -Timeout 10 -ErrorAction SilentlyContinue
}
& $launchPython -X utf8 (Join-Path $PSScriptRoot 'app.py') --port 8002 --lan-ip $address --tls-cert $tlsCert --tls-key $tlsKey @extraArgs
if ($LASTEXITCODE -ne 0) { throw 'Web chua chay. Kiem tra thong bao o tren.' }
