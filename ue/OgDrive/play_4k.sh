#!/bin/zsh
# OGSIM Drive at the display's full native resolution (3456 x 2234 on this MacBook), about 55-70 fps.
cd "$(dirname "$0")"
PAD="-ini:Engine:[ConsoleVariables]:Slate.MacControllerPreferGCImpl=$(python3 "$PWD/pad_mode.py" 2>/dev/null || echo 1)"
exec /Users/Shared/UE_5.8/Engine/Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor "$PWD/OgSim.uproject" /Game/Og/Maps/L_Mumbai -game -fullscreen '-ini:Engine:[/Script/Engine.UserInterfaceSettings]:bAllowHighDPIInGameMode=True' '-OgCvars=r.ScreenPercentage 50' "$PAD" "$@"
