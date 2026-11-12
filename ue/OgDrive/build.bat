@echo off
rem Compiles OGSIM Drive's C++ for the Unreal editor on Windows. Needs Visual Studio 2022 with "Game development with C++".
call "%~dp0win_env.bat" || exit /b 1
call "%UE_ROOT%\Engine\Build\BatchFiles\Build.bat" OgSimEditor Win64 Development -project="%~dp0OgSim.uproject" -waitmutex
