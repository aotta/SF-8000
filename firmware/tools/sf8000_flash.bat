@echo off
rem SF-8000: BOOTSEL with the 1200 baud touch, and firmware update if a .uf2 is given.
rem Drag a .uf2 onto this file, or: sf8000_flash.bat [COMn] [file.uf2]
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0sf8000_flash.ps1" %*
pause
