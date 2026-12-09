param([Parameter(Mandatory)][string]$Address)
$ErrorActionPreference = 'Stop'
$publicPath = Join-Path $PSScriptRoot 'data\tls\SmartRoom-CA.cer'
$sha = [System.Security.Cryptography.SHA256]::Create()
try {
  $projectId = [BitConverter]::ToString($sha.ComputeHash(
    [System.Text.Encoding]::UTF8.GetBytes($PSScriptRoot.ToLowerInvariant()))).Replace('-', '').Substring(0, 24)
} finally {
  $sha.Dispose()
}
$privatePath = Join-Path ([Environment]::GetFolderPath('LocalApplicationData')) "SmartRoom\$projectId"
$certPath = Join-Path $privatePath 'server.pem'
$keyPath = Join-Path $privatePath 'server-key.pem'
$manifestPath = Join-Path $privatePath 'server.json'
$caPath = Join-Path $privatePath 'ca.dpapi'
$mutex = [System.Threading.Mutex]::new($false, "Local\SmartRoom-TLS-$projectId")
$locked = $false
try {
  try { $locked = $mutex.WaitOne([TimeSpan]::FromSeconds(15)) }
  catch [System.Threading.AbandonedMutexException] { $locked = $true }
  if (!$locked) { throw 'Dang chuan bi chung chi trong mot cua so khac.' }

  if ((Test-Path -LiteralPath $manifestPath) -and (Test-Path -LiteralPath $certPath) -and
      (Test-Path -LiteralPath $keyPath) -and (Test-Path -LiteralPath $publicPath)) {
    $manifest = Get-Content -LiteralPath $manifestPath -Raw | ConvertFrom-Json
    if ($manifest.version -eq 1 -and $manifest.address -eq $Address -and [DateTimeOffset]$manifest.expires -gt [DateTimeOffset]::UtcNow.AddDays(14)) {
      return [pscustomobject]@{Certificate=$certPath; Key=$keyPath; PublicCA=$publicPath}
    }
  }
  if ($PSVersionTable.PSEdition -ne 'Core') {
    throw 'Lan dau hoac khi IP doi, mo CHAY.cmd voi PowerShell 7 (pwsh.exe) de tao chung chi.'
  }
  $null = New-Item -ItemType Directory -Path $privatePath,(Split-Path -Parent $publicPath) -Force
  $certificateType = [System.Security.Cryptography.X509Certificates.X509ContentType]
  $storageFlags = [System.Security.Cryptography.X509Certificates.X509KeyStorageFlags]
  $dpapiScope = [System.Security.Cryptography.DataProtectionScope]::CurrentUser
  $now = [DateTimeOffset]::UtcNow
  $expires = $now.AddDays(365)
  $padding = [System.Security.Cryptography.RSASignaturePadding]::Pkcs1
  $sha256 = [System.Security.Cryptography.HashAlgorithmName]::SHA256
  $root = $rootRsa = $leafRsa = $leaf = $null
  try {
    if (Test-Path -LiteralPath $caPath) {
      $encrypted = [System.IO.File]::ReadAllBytes($caPath)
      $pfx = [System.Security.Cryptography.ProtectedData]::Unprotect($encrypted, $null, $dpapiScope)
      try {
        $root = [System.Security.Cryptography.X509Certificates.X509Certificate2]::new(
          $pfx, [string]'', $storageFlags::EphemeralKeySet)
      } finally {
        [Array]::Clear($pfx, 0, $pfx.Length)
      }
      if ([DateTimeOffset]$root.NotAfter -le $now.AddDays(30)) {
        $root.Dispose()
        $root = $null
      }
    }
    if (!$root) {
      $rootRsa = [System.Security.Cryptography.RSA]::Create(3072)
      $rootRequest = [System.Security.Cryptography.X509Certificates.CertificateRequest]::new(
        'CN=Smart Room LAN CA', $rootRsa, $sha256, $padding)
      $rootRequest.CertificateExtensions.Add([System.Security.Cryptography.X509Certificates.X509BasicConstraintsExtension]::new($true, $true, 0, $true))
      $usage = [System.Security.Cryptography.X509Certificates.X509KeyUsageFlags]
      $rootRequest.CertificateExtensions.Add([System.Security.Cryptography.X509Certificates.X509KeyUsageExtension]::new(($usage::KeyCertSign -bor $usage::CrlSign), $true))
      $rootRequest.CertificateExtensions.Add([System.Security.Cryptography.X509Certificates.X509SubjectKeyIdentifierExtension]::new($rootRequest.PublicKey, $false))
      $root = $rootRequest.CreateSelfSigned($now.AddMinutes(-10), $now.AddYears(5))
      $pfx = $root.Export($certificateType::Pfx, [string]'')
      try {
        $protected = [System.Security.Cryptography.ProtectedData]::Protect($pfx, $null, $dpapiScope)
        [System.IO.File]::WriteAllBytes($caPath, $protected)
      } finally {
        [Array]::Clear($pfx, 0, $pfx.Length)
      }
    }

    if ($expires -ge [DateTimeOffset]$root.NotAfter) {
      $expires = ([DateTimeOffset]$root.NotAfter).AddDays(-1)
    }
    $leafRsa = [System.Security.Cryptography.RSA]::Create(2048)
    $leafRequest = [System.Security.Cryptography.X509Certificates.CertificateRequest]::new(
      "CN=$Address", $leafRsa, $sha256, $padding)
    $san = [System.Security.Cryptography.X509Certificates.SubjectAlternativeNameBuilder]::new()
    $san.AddIpAddress([System.Net.IPAddress]::Parse($Address))
    $leafRequest.CertificateExtensions.Add($san.Build())
    $leafRequest.CertificateExtensions.Add([System.Security.Cryptography.X509Certificates.X509AuthorityKeyIdentifierExtension]::CreateFromCertificate($root, $true, $false))
    $leafUsage = [System.Security.Cryptography.X509Certificates.X509KeyUsageFlags]
    $leafRequest.CertificateExtensions.Add([System.Security.Cryptography.X509Certificates.X509KeyUsageExtension]::new(($leafUsage::DigitalSignature -bor $leafUsage::KeyEncipherment), $true))
    $leafRequest.CertificateExtensions.Add([System.Security.Cryptography.X509Certificates.X509BasicConstraintsExtension]::new($false, $false, 0, $true))
    $eku = [System.Security.Cryptography.OidCollection]::new()
    $null = $eku.Add([System.Security.Cryptography.Oid]::new('1.3.6.1.5.5.7.3.1'))
    $leafRequest.CertificateExtensions.Add([System.Security.Cryptography.X509Certificates.X509EnhancedKeyUsageExtension]::new($eku, $false))
    $serial = [System.Security.Cryptography.RandomNumberGenerator]::GetBytes(16)
    $serial[0] = ($serial[0] -band 0x7f) -bor 1
    $leaf = $leafRequest.Create($root, $now.AddMinutes(-5), $expires, $serial)
    [System.IO.File]::WriteAllText($certPath, $leaf.ExportCertificatePem())
    [System.IO.File]::WriteAllText($keyPath, $leafRsa.ExportPkcs8PrivateKeyPem())
    [System.IO.File]::WriteAllBytes($publicPath, $root.Export($certificateType::Cert))
    @{version=1; address=$Address; expires=$expires.ToString('o')} | ConvertTo-Json -Compress |
      Set-Content -LiteralPath $manifestPath -Encoding ascii
    return [pscustomobject]@{Certificate=$certPath; Key=$keyPath; PublicCA=$publicPath}
  } finally {
    foreach ($obj in @($leaf,$root,$leafRsa,$rootRsa)) {
      if ($obj) { $obj.Dispose() }
    }
  }
} finally {
  if ($locked) { $mutex.ReleaseMutex() }
  $mutex.Dispose()
}
