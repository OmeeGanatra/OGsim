# OGSIM

A driving simulator in two parts. Version 1 is tagged `v1.0`; `main` is version 2.

## OGSIM Drive (Unreal Engine 5.8) — `ue/OgDrive`

Expressway traffic weaving on a 19 km Mumbai loop. `./play.sh` starts it.

- **Start-up**: a neon OGSIM loader, then a garage menu to pick the car, the spawn point (five places on the loop),
  day or night, and how busy the traffic is. Hold W in the menu to rev the engine. TAB returns to the menu from a drive.
- **Cars**: every car is data. `Source/OgNH/Private/OgCar.cpp` is a four-wheel model (per-wheel load transfer,
  combined-slip Pacejka tyres, wheel spin, limited-slip differential, turbo lag, ABS, traction control) that reads
  `SourceArt/Cars/<id>/<id>_spec.json` and `<id>_sound.json`, so each car has its own physics and its own engine
  recordings. `ue/SourceArt/tools/ac_car_spec.py` writes the spec from an Assetto Corsa car mod's data folder. Any car
  with a spec and an imported model shows up in the menu.
- **Traffic** (`OgTraffic.cpp`): vehicles follow each other with the Intelligent Driver Model, signal before they
  ease into another lane, brake for wrecks, and pile up when they cannot. Two rules protect the player: nobody starts
  a lane change while you are closing fast from behind, and vehicles never line up across all three lanes: the one
  that would complete the wall hangs back, so there is always an open lane with room to move into it.
- **Scoring** (`OgGameMode.cpp`): speed points, near misses (near miss / close call / insane), chains, threading the
  needle between two vehicles, a combo multiplier up to x10 on a timer, speed-tier bonuses at 200 / 250 / 300 km/h,
  speed clubs, clean kilometres, ranks from Rookie to The OG, and an end-of-run card. A crash ends the run.
- **Display** (`OgHUD.cpp`): drawn every frame from vector fonts and soft-edged textures in `ue/OgDrive/UI`, so it is
  sharp at any resolution. Motion blur grows gently with speed.

Test flags: `-OgTour` (photographs loader, menu and a drive into `Saved/Shots`), `-OgSkipMenu`, `-OgCar=<id>`,
`-OgTraffic=0|1|2`, `-OgAutopilot -OgAutoKmh=<n>`, `-OgGhost -OgTrafficLog -OgQuitAfter=<s>` (measures how often all
three lanes are blocked), `-OgDyno`, `-OgNoTraffic`.

**Not included in this repository:** the car mods, the converted car models and sounds, and the Unreal `Content`
folder. Those are third-party work or large binaries, so this repo alone does not produce a runnable Unreal build.
Copy-protected mods are not supported and are refused by the converter.

## OGsimBrowser — `OGsimBrowser`

A circuit racer built with three.js: one track (Boson Ring, 3.6 km), AI rivals, and a custom car physics model.

```
cd OGsimBrowser
npm install
npm run dev      # http://localhost:5173
```

Controls: W/S or arrows to drive, Space handbrake, C camera, R reset, Q/E shift.
Sky, ground and tree textures in `OGsimBrowser/public/assets/ph` are CC0 assets from Poly Haven.

## Branding — `branding`

`make_brand.py` builds the neon wordmark, the app icon, store art (`branding/store`), the Unreal splash and the HUD
textures; `make_sounds.py` synthesises the interface sounds. Fonts are Monoton and Rajdhani, both under the SIL Open
Font License (licences in `branding/fonts`).
