# OGSIM

A driving simulator in two parts. Version 1 is tagged `v1.0`; `main` is version 2.

## OGSIM Drive (Unreal Engine 5.8) — `ue/OgDrive`

Expressway traffic weaving on a 19 km Mumbai loop. `./play.sh` starts it.

- **Start-up**: a neon OGSIM loader, then a garage menu to pick the car, the spawn point (five places on the loop),
  day or night, and how busy the traffic is. Hold W in the menu to rev the engine. TAB returns to the menu from a drive.
- **Cars**: every car is data. `Source/OgSim/Private/OgCar.cpp` is a four-wheel model (per-wheel load transfer,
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

## v2.1 changes (driving feel pass)

- **Lane steering** (J toggles): at road speed A/D ask for sideways movement; the car turns as hard as its front tyres allow, never past their grip peak, and straightens itself when the key is released. It holds its lane hands-off round bends and will not steer itself into a wall. Below ~40 km/h steering is direct.
- **Stability control** rides with traction control (T).
- **Crashes**: a hit on traffic banks the run and puts the car back rolling within a second, untouchable for 2.6 s. Walls only cost the combo.
- **HUD**: event feed and last-run card on the left edge, instruments smaller in the bottom-right corner, nothing over the road. HUD shapes are batched (the old HUD cost half the frame time).
- **Display**: the picture size is set at launch (full screen at the desktop size, or `-ResX= -ResY=` for a window), never read from saved settings.
- **Cars**: seven installed (M4 GT3, F10 M5, E46 M3, E92 M3, X5 E53, X6 M, M135i), ten paint colours, all-wheel drive for the SUVs.
- **Test flags**: `-OgKeys` (keyboard-style steering taps), `-OgHandsOff=<kmh>` (lane keeping), `-OgBot=<kmh>` (a key-pressing driver in traffic; add `-OgShotEvery=<s>`), `-OgPaint=<n>`.

## v2.2 changes

- **Cars**: real paint, interiors and glass on all seven (material rebuild: `Scripts/car_masters.py`, `car_rematerial.py`); brake and head lamps lit from each car's own lens materials (`<id>_lights.json`); analog dash needles (`needles` in the spec).
- **Brakes**: never weaker than the front tyres' limit, slightly more bite (130-0 km/h in about 48 m for the road cars).
- **Controllers**: Xbox / PlayStation pads (rumble) through Apple's controller framework, generic HID pads and wheels through Unreal's HID reader; `pad_mode.py` picks at launch. `-OgPadTest` checks what arrives.
- **Force feedback groundwork**: `AOgCar::SteerTorqueNm()` exports the front-axle aligning torque for a future wheel.
- **Menu**: redesigned garage, with paint swatches, DISPLAY (full screen or 16:9 windows) and QUALITY (render scale) rows; full screen lays out below the MacBook notch.
- **Graphics**: late-afternoon sun, sea haze, filmic tone curve, contact shadows; new sea, tower, road, concrete and traffic materials (`Scripts/env_materials.py`).
- **Crashes**: new impact sound set (`branding/make_crash_sounds.py`, sources and the one CC BY 4.0 credit in `branding/SOUND_SOURCES.md`); contacts under 30 km/h cost the combo, not the run.
- **Test flags**: `-OgBrakeTest`, `-OgDay`, `-OgSpawn=<n>`; scripted runs no longer write the player profile.

## v2.3 changes

- **Road lines**: the road material now accounts for Unreal's flipped V coordinate; painted lanes had been one metre off the lanes the game drives on.
- **Skyline**: towers composed from several boxes (setbacks, stepped tiers, twin slabs, podiums, wings) with rooftop plant, water tanks and masts.
- **Traffic**: 18 vehicle types: six shells cut from the installed car models plus rebuilt generated cars, trucks, bus, auto-rickshaw and bike (`tools/traffic_from_cars.py`, `tools/traffic_models.py`, `Scripts/import_traffic.py`; sources in `branding/MODEL_SOURCES.md`).
- **Turbo**: boost follows Assetto Corsa's formula (`MAX_BOOST * rpm/REFERENCE_RPM * throttle^GAMMA`, wastegate cap); `ac_car_spec.py --engine <cars>` refreshes the curves. One steady whistle loop (`branding/make_turbo_sound.py`) replaces the looped spool-up recordings; the blow-off valve only sounds after a real pull; the E92 is flagged as supercharged.
- **Direct steering (J off)** on keys: reduced lock at speed, straightens on release, holds its lane hands-off, eases off before a wall. `-OgNoLane` tests it.
- **Test flags**: `-OgLaneDebug` (draws the game's lanes on the road), `-OgCam=<n>`.

## Windows

See [WINDOWS.md](WINDOWS.md): clone, then run `ue\\OgDrive\\play.bat`. The game content is in this repository so a fresh clone can build and run; the repository must stay private because the car models are converted from third-party mods.

## v2.4 changes

- Project and modules renamed **OgSim**. The game always runs full screen.
- **Damage** (menu: Off / Cosmetic / Realistic): punctures and blowouts, toe and camber knocked out, buckled rims, collapsed suspension, radiator leaks and overheating, engine power loss and misfire, broken lamps and glass, crumpled and scraped bodywork, steam and oil smoke, a damage panel. R repairs.
- **Weather** (menu): clear, cloudy, overcast, rain, thunderstorm, snow, with wind; wet and snowy road materials, grip changes, spray.
- **Graphics** (menu): STANDARD (laptop) or TURBO (full lighting; default on Windows).
- Traffic wrecks no longer get launched; exhaust flames from each car's `flames.ini`; cockpit camera anchored to each car's steering wheel; mirror placeholder textures replaced.
- Test flags: `-OgDamageTest`, `-OgWeather=<0..5>`, `-OgDamage=<0..2>`, `-OgTurbo` / `-OgStandard`, `-OgFlames`, `-OgCam=<n>`. Test photographs are rendered off-screen (`OgShot`) so they work in full screen.

## v2.5 changes

- **One steering model.** Lane steering, its J toggle and every road-following aid are removed. Keys, pad or wheel turn the front wheels; the wheel self-centres; the car goes where it points. Full key/stick lock is scaled with speed (all the grip when manoeuvring, about 0.34 g from 200 km/h). Traction control now protects sideways grip when cornering and stability control acts earlier (both on T).
- **Damage follows the hit.** Contact point is the nearest point of the other vehicle's outline; severity is the speed lost in the blow; metal is pushed the way the other surface moved; walls hit the leading corner or scrape the flank. Materials show scratches, creases, folds and local glass cracking by dent depth.
- The test driver (`-OgBot=`) steers the real wheel with key presses. `-OgNoESC`, `-OgBotDebug`, `-OgBotAnalog` for diagnosis.
