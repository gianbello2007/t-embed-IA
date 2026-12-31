# Cria a chave que assina o aplicativo Android e ajuda a guardá-la nos segredos
# do repositório. Roda no Windows PowerShell, sem instalar nada. A chave não é
# gravada em disco nem mostrada na tela: ela só passa pela área de transferência,
# fora do histórico do Windows, e some de lá no fim.
$ErrorActionPreference = 'Stop'

function New-TEmbedKey {
    $bytes = New-Object byte[] 32
    $random = [Security.Cryptography.RandomNumberGenerator]::Create()
    $random.GetBytes($bytes)
    $random.Dispose()
    $password = -join ($bytes | ForEach-Object { $_.ToString('x2') })

    $rsa = New-Object Security.Cryptography.RSACng 3072
    $request = New-Object Security.Cryptography.X509Certificates.CertificateRequest(
        'CN=T-Embed', $rsa,
        [Security.Cryptography.HashAlgorithmName]::SHA256,
        [Security.Cryptography.RSASignaturePadding]::Pkcs1)
    $now = [DateTimeOffset]::UtcNow
    $certificate = $request.CreateSelfSigned($now.AddDays(-1), $now.AddYears(30))
    $type = [Security.Cryptography.X509Certificates.X509ContentType]::Pfx
    $file = [Convert]::ToBase64String($certificate.Export($type, $password))
    $certificate.Dispose()
    $rsa.Dispose()
    [pscustomobject]@{ File = $file; Password = $password }
}

function Set-PrivateClipboard([string]$text) {
    Add-Type -AssemblyName System.Windows.Forms
    $data = New-Object Windows.Forms.DataObject
    $data.SetText($text)
    # O Windows não guarda no histórico nem envia para outros aparelhos.
    foreach ($name in 'ExcludeClipboardContentFromMonitorProcessing',
                      'CanIncludeInClipboardHistory', 'CanUploadToCloudClipboard') {
        $data.SetData($name, (New-Object IO.MemoryStream (, [byte[]](0, 0, 0, 0))))
    }
    [Windows.Forms.Clipboard]::SetDataObject($data, $true)
}

function Start-TEmbedKey {
    $page = 'https://github.com/gianbello2007/t-embed-IA/settings/secrets/actions/new'
    $key = New-TEmbedKey
    try {
        $step = 0
        foreach ($secret in @(@('TEMBED_KEYSTORE_BASE64', $key.File),
                              @('TEMBED_KEYSTORE_PASSWORD', $key.Password))) {
            $step++
            Set-PrivateClipboard $secret[1]
            Start-Process $page
            Write-Host ''
            Write-Host "Segredo $step de 2. O valor já está copiado." -ForegroundColor Yellow
            Write-Host '  1. Na página que abriu, escreva em Name:'
            Write-Host "       $($secret[0])" -ForegroundColor Cyan
            Write-Host '  2. Clique no campo Secret e aperte Ctrl+V.'
            Write-Host '  3. Clique em Add secret.'
            Read-Host 'Depois disso, aperte Enter aqui' | Out-Null
        }
    } finally {
        [Windows.Forms.Clipboard]::Clear()
    }
    Write-Host 'Pronto. Pode fechar esta janela.' -ForegroundColor Green
}

if (-not $env:TEMBED_KEY_TEST) { Start-TEmbedKey }
