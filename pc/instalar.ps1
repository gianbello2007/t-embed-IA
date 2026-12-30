# Instala (ou atualiza) o T-Embed PC só para este usuário, sem administrador:
#   %LOCALAPPDATA%\T-Embed PC\app    o programa
#   %LOCALAPPDATA%\T-Embed PC\venv   Python isolado com as bibliotecas
#   %LOCALAPPDATA%\T-Embed PC\dados  ajustes e registro
param([switch]$SemAbrir)

$ErrorActionPreference = 'Stop'
$destino = Join-Path $env:LOCALAPPDATA 'T-Embed PC'
$app = Join-Path $destino 'app'
$venv = Join-Path $destino 'venv'
$python = Join-Path $venv 'Scripts\python.exe'
$pythonw = Join-Path $venv 'Scripts\pythonw.exe'

function Etapa($texto) { Write-Host "`n> $texto" -ForegroundColor DarkYellow }

# No PowerShell 5.1 qualquer texto na saída de erro de um programa pararia o
# script; aqui só o código de saída conta.
function Rodar([scriptblock]$comando) {
  $antes = $ErrorActionPreference
  $ErrorActionPreference = 'Continue'
  try { & $comando } finally { $ErrorActionPreference = $antes }
}

function Achar-Python {
  $teste = 'import struct,sys,tkinter,venv; print(sys.executable if struct.calcsize("P") == 8 else "")'
  foreach ($versao in '3.13', '3.12', '3.14') {
    $candidatos = @("$env:LOCALAPPDATA\Programs\Python\Python$($versao.Replace('.', ''))\python.exe",
                    "$env:ProgramFiles\Python$($versao.Replace('.', ''))\python.exe")
    if (Get-Command py.exe -ErrorAction SilentlyContinue) {
      $achado = Rodar { py.exe "-$versao" -c $teste.Replace('"', '\"') 2>$null }
      if ($LASTEXITCODE -eq 0 -and $achado) { return "$achado".Trim() }
    }
    foreach ($caminho in $candidatos) { if (Test-Path $caminho) { return $caminho } }
  }
  return $null
}

try {
  Write-Host 'T-Embed PC' -ForegroundColor White
  Etapa 'Procurando o Python'
  $base = Achar-Python
  if (-not $base) {
    if (-not (Get-Command winget.exe -ErrorAction SilentlyContinue)) {
      throw 'Instale o Python 3.13 (64 bits) em https://www.python.org/downloads/ e abra este instalador de novo.'
    }
    Etapa 'Instalando o Python 3.13'
    Rodar { winget.exe install --exact --id Python.Python.3.13 --scope user --silent --accept-package-agreements --accept-source-agreements | Out-Host }
    $base = Achar-Python
    if (-not $base) { throw 'O Python não foi instalado. Instale o Python 3.13 em https://www.python.org/downloads/ e abra este instalador de novo.' }
  }
  Write-Host $base

  Etapa 'Copiando o programa'
  # Só o próprio T-Embed PC, que travaria os arquivos durante a atualização.
  Get-Process python, pythonw -ErrorAction SilentlyContinue |
    Where-Object { $_.Path -and $_.Path.StartsWith($venv, [StringComparison]::OrdinalIgnoreCase) } | Stop-Process -Force
  New-Item -ItemType Directory -Force $destino | Out-Null
  if (Test-Path $app) { Remove-Item $app -Recurse -Force }
  Copy-Item (Join-Path $PSScriptRoot 'app') $app -Recurse
  Get-ChildItem $app -Recurse -File | Unblock-File

  Etapa 'Instalando as bibliotecas (alguns minutos na primeira vez)'
  if (-not (Test-Path $python)) {
    Rodar { & $base -m venv $venv }
    if ($LASTEXITCODE -ne 0) { throw 'Não consegui criar o ambiente do Python.' }
  }
  Rodar { & $python -m pip install --disable-pip-version-check --upgrade --quiet -r (Join-Path $app 'requirements.txt') | Out-Host }
  if ($LASTEXITCODE -ne 0) { throw 'Não consegui baixar as bibliotecas. Confira a internet e tente de novo.' }

  Rodar { & $python -c 'import faster_whisper' 2>$null }
  if ($LASTEXITCODE -ne 0) {
    Etapa 'Instalando o Visual C++ da Microsoft (o Windows vai pedir permissão)'
    Rodar { winget.exe install --exact --id Microsoft.VCRedist.2015+.x64 --silent --accept-package-agreements --accept-source-agreements | Out-Host }
    Rodar { & $python -c 'import faster_whisper' }
    if ($LASTEXITCODE -ne 0) { throw 'O reconhecimento de voz não abriu neste computador.' }
  }

  Etapa 'Baixando o modelo de voz (uns 480 MB, só na primeira vez)'
  $abrir = Join-Path $app 'iniciar.pyw'
  Rodar { & $python $abrir --baixar-voz | Out-Host }
  if ($LASTEXITCODE -ne 0) { throw 'O modelo de voz não foi baixado. Confira a internet e tente de novo.' }

  Etapa 'Criando os atalhos'
  $shell = New-Object -ComObject WScript.Shell
  foreach ($pasta in [Environment]::GetFolderPath('Programs'), [Environment]::GetFolderPath('Desktop')) {
    $atalho = $shell.CreateShortcut((Join-Path $pasta 'T-Embed PC.lnk'))
    $atalho.TargetPath = $pythonw
    $atalho.Arguments = "`"$abrir`""
    $atalho.WorkingDirectory = $app
    $atalho.Description = 'Executa no computador os comandos falados no T-Embed'
    $atalho.Save()
  }

  Write-Host "`nPronto. O T-Embed PC está no menu Iniciar e na Área de Trabalho." -ForegroundColor Green
  if (-not $SemAbrir) { Start-Process $pythonw "`"$abrir`"" -WorkingDirectory $app }
} catch {
  Write-Host "`n$($_.Exception.Message)" -ForegroundColor Red
  exit 1
}
