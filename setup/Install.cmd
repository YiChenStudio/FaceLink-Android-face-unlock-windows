@echo off
rem Double-click to run the FaceLink unlock installer elevated.
rem It asks for the Windows sign-in password (Microsoft account password, not PIN).
powershell -NoProfile -ExecutionPolicy Bypass -Command "Start-Process -FilePath 'powershell.exe' -Verb RunAs -ArgumentList '-NoProfile','-ExecutionPolicy','Bypass','-NoExit','-File','%~dp0install.ps1','-AutoStartWatcher'"
