#!/bin/zsh
# OGSIM Drive, full screen at the display's native resolution.
cd "$(dirname "$0")"
exec /Users/Shared/UE_5.8/Engine/Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor "$PWD/OgNH.uproject" /Game/Og/Maps/L_Mumbai -game -fullscreen "$@"
