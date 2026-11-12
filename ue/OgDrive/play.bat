@echo off
rem OGSIM Drive, full screen. Builds first if the game has not been compiled on this machine yet.
rem Extra options are passed through, e.g.  play.bat -OgCar=bmw_m4_gt3 -OgSkipMenu
call "%~dp0win_env.bat" || exit /b 1
if not exist "%~dp0Binaries\Win64\UnrealEditor-OgSim.dll" call "%~dp0build.bat" || exit /b 1
start "" "%UE_ROOT%\Engine\Binaries\Win64\UnrealEditor.exe" "%~dp0OgSim.uproject" /Game/Og/Maps/L_Mumbai -game -fullscreen %*
