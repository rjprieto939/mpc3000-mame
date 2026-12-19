@echo off
rem Instala el VST3 y el emulador para que el plugin los encuentre.
set DEST=%APPDATA%\MPC3000-Studio\mame
xcopy /E /I /Y "%~dp0MPC3000-MAME" "%DEST%" >nul
xcopy /E /I /Y "%~dp0MPC3000 Studio.vst3" "%CommonProgramFiles%\VST3\MPC3000 Studio.vst3" >nul
if errorlevel 1 (
  echo Para copiar el VST3 hace falta ejecutar este archivo como administrador.
) else (
  echo Listo: VST3 en %CommonProgramFiles%\VST3 y emulador en %DEST%
)
pause
