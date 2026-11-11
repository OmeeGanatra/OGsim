#!/bin/zsh
# OGSIM Drive: expressway traffic weaving. Car comes from SourceArt/Cars (default: BMW F10 M5; -HiggsCar=<id> for another).
# W/S throttle+brake, A/D steer, Space handbrake, C camera, R reset, N day/night, T traction control.
cd "$(dirname "$0")"
exec /Users/Shared/UE_5.8/Engine/Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor "$PWD/HiggsNH.uproject" /Game/Higgs/Maps/L_Mumbai -game -windowed -ResX=1920 -ResY=1080 "$@"
