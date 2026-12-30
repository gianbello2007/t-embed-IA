@echo off
title Instalar o T-Embed PC
if not exist "%~dp0instalar.ps1" (
  echo Extraia o arquivo .zip inteiro para uma pasta e abra o Instalar.bat de la.
  pause
  exit /b 1
)
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0instalar.ps1" %*
if errorlevel 1 (
  pause
  exit /b 1
)
