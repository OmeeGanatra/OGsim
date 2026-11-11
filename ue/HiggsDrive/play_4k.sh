#!/bin/zsh
# OGSIM Drive at the display's full native resolution (3456 x 2234 on this MacBook), about 55-70 fps.
cd "$(dirname "$0")"
exec /Users/Shared/UE_5.8/Engine/Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor "$PWD/HiggsNH.uproject" /Game/Higgs/Maps/L_Mumbai -game -fullscreen '-ini:Engine:[/Script/Engine.UserInterfaceSettings]:bAllowHighDPIInGameMode=True' '-HiggsCvars=r.ScreenPercentage 50' "$@"
