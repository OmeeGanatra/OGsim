# Sound sources

## Impact set (`ue/OgDrive/UI/audio/crash_*.wav`, `wall_hit_*.wav`, `scrape_loop.wav`)

Built by `branding/make_crash_sounds.py`.

- **Metal, plastic, concrete, debris, scrape:** synthesised in that script (no samples).
- **Glass layer in `crash_heavy_0..2`:** real recordings, trimmed, high-passed and mixed under the synthesised layers.
  - "Glass breaking", "Glass breaking 3", "Glass breaking 4" by **Gravity Sound**, licence **CC BY 4.0**
    (https://creativecommons.org/licenses/by/4.0/), from Wikimedia Commons:
    - https://commons.wikimedia.org/wiki/File:Glass_breaking_(Gravity_Sound).wav
    - https://commons.wikimedia.org/wiki/File:Glass_breaking_3_(Gravity_Sound).wav
    - https://commons.wikimedia.org/wiki/File:Glass_breaking_4_(Gravity_Sound).wav
  - Originals are kept unmodified in `branding/audio_src/` (`glass_1.wav`, `glass_3.wav`, `glass_4.wav`).
  - CC BY requires credit wherever the game is distributed (credits screen / store page): "Glass breaking sounds by Gravity Sound, CC BY 4.0, modified."

## Interface sounds (`ui_*.wav`, `whoosh.wav`)

Synthesised by `branding/make_sounds.py` (no samples).
