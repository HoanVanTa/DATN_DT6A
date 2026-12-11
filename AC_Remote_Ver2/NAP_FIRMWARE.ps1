[CmdletBinding()]
param(
    [ValidatePattern('^COM[1-9][0-9]*$')]
    [string]$Port = 'COM9',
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

try {
    $script:cliPath = Resolve-ArduinoCli
    if (-not $BuildDirectory) {
        $BuildDirectory = Join-Path $workspaceDirectory 'tmp\ac-remote-ver2-upload'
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
        Write-Host 'WhatIf: chua bien dich va chua nap.'
        if (-not $CompileOnly) {
            Write-Host ('Sau bien dich se nap qua USB ' + $Port + '.')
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
    Write-Host ('Dang nap vao ' + $Port + '. Dong Serial Monitor va ngat che do thu USB tren web neu dang dung.')
    $uploadExitCode = Invoke-ArduinoCommand -Arguments $uploadArguments -LogPath (Join-Path $BuildDirectory 'upload.log')
    if ($uploadExitCode -ne 0) {
        throw ('Nap that bai. Dong Serial Monitor/Serial Plotter va chuong trinh khac dang giu ' + $Port + ', kiem tra cap USB/cong COM, roi chay lai.')
    }
    Write-Host 'Nap thanh cong. Rut USB, chuyen sang nguon adapter va kiem tra Wi-Fi trong tab Dem nguoi.'
} catch {
    Write-Host ('LOI: ' + $_.Exception.Message) -ForegroundColor Red
    exit 1
}
