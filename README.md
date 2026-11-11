# OGSIM

A driving simulator in two parts.

## OGSIM (browser)

A circuit racer built with three.js: one track (Boson Ring, 3.6 km), AI rivals, and a custom car physics model.

```
npm install
npm run dev      # http://localhost:5173
```

Controls: W/S or arrows to drive, Space handbrake, C camera, R reset, Q/E shift.

Sky, ground and tree textures in `public/assets/ph` are CC0 assets from Poly Haven.

## OGSIM Drive (Unreal Engine 5.8)

Expressway traffic weaving in `ue/HiggsDrive`. The car is a four-wheel model written in C++
(`Source/HiggsNH/Private/HiggsCar.cpp`): per-wheel load transfer, combined-slip Pacejka tyres, wheel spin,
a limited-slip differential, turbo lag, ABS and traction control.

Car data is read at start from a spec file that `ue/SourceArt/tools/ac_car_spec.py` generates from an
Assetto Corsa car mod's data folder. `ue/SourceArt/tools` also holds the model converter (Blender) and the
`data.acd` unpacker.

**Not included in this repository:** the car mods, the converted car models and sounds, and the Unreal
`Content` folder. Those are third-party work or large binaries, so this repo alone does not produce a
runnable Unreal build. Copy-protected mods are not supported and are refused by the converter.

Internal names in the Unreal project (module `HiggsNH`, classes `AHiggsCar` and so on) keep the project's
earlier working name.
