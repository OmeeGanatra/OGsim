#!/bin/zsh
# OGSIM Drive, full screen at the display's native resolution.
cd "$(dirname "$0")"
PAD="-ini:Engine:[ConsoleVariables]:Slate.MacControllerPreferGCImpl=$(python3 "$PWD/pad_mode.py" 2>/dev/null || echo 1)"
exec /Users/Shared/UE_5.8/Engine/Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor "$PWD/OgSim.uproject" /Game/Og/Maps/L_Mumbai -game -fullscreen "$PAD" "$@"
