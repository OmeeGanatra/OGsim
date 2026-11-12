#!/bin/zsh
# Export gauge needles for the given cars:  needles_run.sh <car> [<car> ...]
A="$(cd "$(dirname "$0")/.." && pwd)"
for c in "$@"; do
  OG_SOURCEART="$A" /Applications/Blender.app/Contents/MacOS/Blender -b --factory-startup --python-expr "__file__='$A/tools/kn5_to_blend.py'; CAR_DIR='$A/Cars/_raw/$c/$c'; exec(open(__file__).read()); CAR='$c'; __file__='$A/tools/car_needles.py'; exec(open(__file__).read())" 2>&1 | grep -E "^NEEDLE|Error|Traceback|  File|encrypted"
done
