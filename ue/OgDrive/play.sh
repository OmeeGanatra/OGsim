#!/bin/zsh
# OGSIM Drive, full screen (the game always runs full screen; tests too): expressway traffic weaving. Pick the car, spawn point, time and traffic in the start menu (-OgCar=<id> -OgSkipMenu to skip it).
# W/S throttle+brake, A/D steer, Space handbrake, C camera, R reset, N day/night, T traction control, TAB back to the menu.
cd "$(dirname "$0")"
PAD="-ini:Engine:[ConsoleVariables]:Slate.MacControllerPreferGCImpl=$(python3 "$PWD/pad_mode.py" 2>/dev/null || echo 1)"
exec /Users/Shared/UE_5.8/Engine/Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor "$PWD/OgSim.uproject" /Game/Og/Maps/L_Mumbai -game -fullscreen "$PAD" "$@"
