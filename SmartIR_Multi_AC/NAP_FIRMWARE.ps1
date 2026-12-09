[CmdletBinding()]
param(
    [ValidatePattern('^COM[1-9][0-9]*$')]
    [string]$Port = 'COM9',
    [string]$WebUrl = 'http://127.0.0.1:8000',
    [string]$ArduinoCli = '',
    [string]$BuildDirectory = '',
    [switch]$CompileOnly,
    [switch]$WhatIf
)

$ErrorActionPreference = 'Stop'
$sketchDirectory = $PSScriptRoot
$workspaceDirectory = Split-Path -Parent $sketchDirectory
$fqbn = 'esp32:esp32:esp32s3:UploadSpeed=115200,USBMode=hwcdc,CDCOnBoot=cdc,CPUFreq=240,FlashMode=qio,FlashSize=4M,PartitionScheme=noota_ffat,PSRAM=disabled,EraseFlash=none'

function Resolve-ArduinoCli {
    if ($ArduinoCli) {
        if (-not (Test-Path -LiteralPath $ArduinoCli -PathType Leaf)) {
            throw 'Khong tim thay Arduino CLI tai duong dan da chon.'
        }
        return (Resolve-Path -LiteralPath $ArduinoCli).Path
    }
    foreach ($commandName in @('arduino-cli.exe', 'arduino-cli')) {
        $command = Get-Command $commandName -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
        if ($command) { return $command.Source }
    }
    $bundledCli = 'D:\Arduino\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe'
    if (Test-Path -LiteralPath $bundledCli -PathType Leaf) { return $bundledCli }
    throw 'Khong tim thay Arduino CLI. Dung -ArduinoCli de chi duong dan arduino-cli.exe.'
}

function Invoke-ArduinoCommand {
    param([string[]]$Arguments, [string]$LogPath)
    $previousPreference = $ErrorActionPreference
    try {
        $ErrorActionPreference = 'Continue'
        $commandOutput = & $script:cliPath @Arguments 2>&1
        $commandExitCode = $LASTEXITCODE
    } finally {
        $ErrorActionPreference = $previousPreference
    }
    $safeOutput = @($commandOutput | ForEach-Object {
        $line = $_.ToString()
        if ($line -match 'SMARTIR_CHAT_KEY|SMARTIR_WIFI_PASSWORD|X-AC-Key') {
            '[Dong chua thong tin rieng da duoc an]'
        } else { $line }
    })
    $safeOutput | Set-Content -LiteralPath $LogPath -Encoding UTF8
    foreach ($line in $safeOutput) { Write-Host $line }
    return $commandExitCode
}

function Suspend-WebUsb {
    param([uri]$Address)
    # Only a local web server may receive the local session token.
    if (-not $Address.IsAbsoluteUri -or $Address.Scheme -ne 'http' -or
        -not $Address.IsLoopback -or $Address.UserInfo -or
        $Address.AbsolutePath -ne '/' -or $Address.Query -or $Address.Fragment) {
        throw 'WebUrl phai la HTTP tren localhost, vi du http://127.0.0.1:8000.'
    }
    try {
        $listeners = @(Get-NetTCPConnection -State Listen -ErrorAction Stop |
            Where-Object { $_.LocalPort -eq $Address.Port })
    } catch {
        throw 'Khong kiem tra duoc web local. Chua nap de tranh tranh chap cong USB.'
    }
    if (-not $listeners.Count) {
        Write-Host 'Khong co web dang nghe tai dia chi nay; tiep tuc nap.'
        return
    }
    $baseUrl = $Address.GetLeftPart([System.UriPartial]::Authority)
    try {
        $before = Invoke-RestMethod -Uri ($baseUrl + '/api/people/status') -TimeoutSec 5 -MaximumRedirection 0
        if ($before.PSObject.Properties.Name -notcontains 'usb_connected' -or
            $before.PSObject.Properties.Name -notcontains 'port') {
            throw 'Dich vu tai WebUrl khong phai web cam bien du kien.'
        }
        if ($before.transport -eq 'wifi' -and $before.usb_connected -eq $false -and $null -eq $before.port) {
            Write-Host 'Web dang doc cam bien qua Wi-Fi. Co the nap qua USB.'
            return
        }
        $session = Invoke-RestMethod -Uri ($baseUrl + '/api/session') -TimeoutSec 5 -MaximumRedirection 0
        if ($session.token -isnot [string] -or $session.token.Length -lt 16) {
            throw 'Khong lay duoc phien web hop le.'
        }
        $headers = @{ 'X-Chat-Token' = $session.token; 'Origin' = $baseUrl }
        $reply = Invoke-RestMethod -Uri ($baseUrl + '/api/people/disconnect') -Method Post `
            -Headers $headers -ContentType 'application/json' -Body '{}' -TimeoutSec 10 -MaximumRedirection 0
        if ($reply.ok -ne $true) { throw 'Web chua xac nhan ngat USB.' }
        $after = Invoke-RestMethod -Uri ($baseUrl + '/api/people/status') -TimeoutSec 5 -MaximumRedirection 0
        if ($after.PSObject.Properties.Name -notcontains 'usb_connected' -or
            $after.PSObject.Properties.Name -notcontains 'port' -or
            $after.usb_connected -isnot [bool] -or $after.usb_connected -ne $false -or $null -ne $after.port) {
            throw 'Web van giu hoac dang thu mo lai cong USB.'
        }
    } catch {
        throw 'Khong tam ngat USB tren web duoc. Chua nap firmware. Kiem tra WebUrl va web, roi thu lai.'
    }
    Write-Host 'Da tam ngat USB cua phan dem nguoi. Web dieu hoa van duoc giu nguyen.'
}

try {
    $script:cliPath = Resolve-ArduinoCli
    if (-not $BuildDirectory) {
        $BuildDirectory = Join-Path $workspaceDirectory 'tmp\smartir-sr05-build'
    }
    $BuildDirectory = [System.IO.Path]::GetFullPath($BuildDirectory)
    $globalArguments = @()
    $ideConfig = Join-Path $env:USERPROFILE '.arduinoIDE\arduino-cli.yaml'
    if (Test-Path -LiteralPath $ideConfig -PathType Leaf) {
        $globalArguments = @('--config-file', $ideConfig)
    }
    $compileArguments = $globalArguments + @('compile', '--fqbn', $fqbn, '--build-path', $BuildDirectory, $sketchDirectory)
    $uploadArguments = $globalArguments + @('upload', '--fqbn', $fqbn, '--port', $Port, '--input-dir', $BuildDirectory, $sketchDirectory)
    if ($WhatIf) {
        Write-Host ('Arduino CLI: ' + $script:cliPath)
        Write-Host ('Sketch: ' + $sketchDirectory)
        Write-Host ('Build: ' + $BuildDirectory)
        Write-Host ('FQBN: ' + $fqbn)
        Write-Host 'WhatIf: se bien dich truoc; chua bien dich, chua doi ket noi USB.'
        if (-not $CompileOnly) {
            Write-Host ('Sau bien dich se tam ngat USB qua ' + $WebUrl + ', roi nap ' + $Port + '.')
        }
        exit 0
    }
    New-Item -ItemType Directory -Path $BuildDirectory -Force | Out-Null
    Write-Host 'Dang bien dich firmware ghep IR + dem nguoi. USB van hoat dong trong luc bien dich.'
    $compileExitCode = Invoke-ArduinoCommand -Arguments $compileArguments -LogPath (Join-Path $BuildDirectory 'compile.log')
    if ($compileExitCode -ne 0) { throw 'Bien dich that bai. Chua ngat USB va chua nap firmware. Xem compile.log trong thu muc build.' }
    if ($CompileOnly) {
        Write-Host ('Bien dich thanh cong. Chua nap firmware. Build: ' + $BuildDirectory)
        exit 0
    }
    Suspend-WebUsb -Address ([uri]$WebUrl)
    Write-Host ('Dang nap vao ' + $Port + '. Hay dong Serial Monitor trong Arduino IDE.')
    $uploadExitCode = Invoke-ArduinoCommand -Arguments $uploadArguments -LogPath (Join-Path $BuildDirectory 'upload.log')
    if ($uploadExitCode -ne 0) {
        throw ('Nap that bai. Dong Serial Monitor/Serial Plotter va chuong trinh khac dang giu ' + $Port + ', kiem tra cap USB/cong COM, roi chay lai. USB tren web van tam ngat.')
    }
    Write-Host 'Nap thanh cong. Rut USB, chuyen sang nguon adapter va kiem tra Wi-Fi trong tab Dem nguoi.'
} catch {
    Write-Host ('LOI: ' + $_.Exception.Message) -ForegroundColor Red
    exit 1
}
