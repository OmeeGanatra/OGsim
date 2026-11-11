#!/bin/zsh
# OGSIM Drive, full screen at the display's native resolution.
cd "$(dirname "$0")"
exec /Users/Shared/UE_5.8/Engine/Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor "$PWD/HiggsNH.uproject" /Game/Higgs/Maps/L_Mumbai -game -fullscreen "$@"
