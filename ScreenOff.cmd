@echo off
cd /d "%~dp0"
echo Unplug USB and lock the phone. Waiting for screen off for up to 90 seconds.
for /L %%i in (1,1,15) do (
  FaceLink.exe P > state.tmp
  type state.tmp
  findstr /C:"SCREEN_OFF" state.tmp >nul && goto ready
  timeout /t 5 /nobreak >nul
)
echo No screen-off response.
goto end
:ready
FaceLink.exe PC-C-C-C-C
:end
pause
