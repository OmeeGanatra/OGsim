"""Average colour and alpha of every converted car texture -> SourceArt/Cars/<car>/<car>_texstats.json.
The Unreal material setup reads it to tell blank / white / coloured textures apart (it cannot look at pixels itself).
python3 tex_stats.py <car> [<car> ...]   (needs Pillow)"""
import json, os, sys
from PIL import Image
ART = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
for car in sys.argv[1:]:
    d = f'{ART}/Cars/{car}/textures_png'; out = {}
    for f in sorted(os.listdir(d)):
        try:
            im = Image.open(f'{d}/{f}').convert('RGBA').resize((24, 24), Image.BILINEAR)
            px = list(im.getdata()); n = len(px)
            out[f] = [round(sum(p[i] for p in px) / n / 255, 3) for i in range(4)]
        except Exception as e:
            print(car, f, e)
    json.dump(out, open(f'{ART}/Cars/{car}/{car}_texstats.json', 'w'), indent=0)
    print(car, len(out), 'textures')
