#!/bin/zsh
# OGSIM Drive: expressway traffic weaving. Pick the car, spawn point, time and traffic in the start menu (-OgCar=<id> -OgSkipMenu to skip it).
# W/S throttle+brake, A/D steer, Space handbrake, C camera, R reset, N day/night, T traction control, TAB back to the menu.
cd "$(dirname "$0")"
exec /Users/Shared/UE_5.8/Engine/Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor "$PWD/OgNH.uproject" /Game/Og/Maps/L_Mumbai -game -windowed -ResX=1920 -ResY=1080 "$@"
