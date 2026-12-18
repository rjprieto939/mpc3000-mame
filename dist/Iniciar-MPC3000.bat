@echo off
rem Inicia la MPC3000 y conecta solo el primer controlador MIDI USB que encuentre (MPK, MPC, Akai...).
cd /d "%~dp0"
if not exist "roms\mpc3000\*" (
  echo Faltan las ROMs. Lee roms\mpc3000\LEEME.txt
  pause
  exit /b 1
)
set "MIDI="
for /f "usebackq delims=" %%L in (`powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0buscar-midi.ps1"`) do set "MIDI=%%L"
set "DISCO="
if not "%~1"=="" set DISCO=-flop "%~1"
if defined MIDI (
  echo Controlador MIDI: %MIDI%
  start "" mpc3000.exe mpc3000 -midiin "%MIDI%" %DISCO%
) else (
  echo No se encontro controlador MIDI. Arrancando sin MIDI IN.
  start "" mpc3000.exe mpc3000 %DISCO%
)
