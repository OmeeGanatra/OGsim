@echo off
rem Finds the Unreal Engine 5.8 install (Epic launcher registry entry, then the default folder). Sets UE_ROOT.
set "UE_ROOT="
for /f "tokens=2,*" %%A in ('reg query "HKLM\SOFTWARE\EpicGames\Unreal Engine\5.8" /v InstalledDirectory 2^>nul ^| find "InstalledDirectory"') do set "UE_ROOT=%%B"
if not defined UE_ROOT if exist "C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe" set "UE_ROOT=C:\Program Files\Epic Games\UE_5.8"
if not defined UE_ROOT (
  echo Unreal Engine 5.8 was not found. Install it from the Epic Games Launcher, or set UE_ROOT to its folder and run again.
  exit /b 1
)
exit /b 0
