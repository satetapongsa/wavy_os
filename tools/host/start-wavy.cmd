@echo off
rem Starts Wavy OS in VirtualBox together with the helper that lets it see the Wi-Fi networks around.
start "Wavy OS Wi-Fi" /min powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File "%~dp0wifi-share.ps1" -Start
