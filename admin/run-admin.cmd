@echo off
rem Dev launcher: Qt runtime comes from the MSYS2 UCRT64 prefix until the app is deployed.
set PATH=C:\msys64\ucrt64\bin;%PATH%
start "" "%~dp0build\vessel-admin.exe"
