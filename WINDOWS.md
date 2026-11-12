# OGSIM on Windows

The repository holds everything the game needs: code, content, and each car's data files. Nothing has been built or
run on Windows yet, so the first build may need small compiler fixes (see the end).

## One-time setup
1. **Unreal Engine 5.8** from the Epic Games Launcher (default install folder is fine).
2. **Visual Studio 2022** (Community is enough) with the workload **Game development with C++**, plus the
   **Windows 10/11 SDK** and **.NET 6/8 SDK** components the Unreal installer page lists.
3. **Git for Windows**. Clone with long paths on: `git config --global core.longpaths true`, then
   `git clone https://github.com/OmeeGanatra/OGsim.git` (about 700 MB).

## Build and play
- Double-click **`ue\OgDrive\play.bat`**. The first run compiles the game (a few minutes), then starts it full screen.
  Later runs start straight away. `ue\OgDrive\build.bat` compiles without starting.
- Or open `ue\OgDrive\OgSim.uproject`; when Unreal says the modules are missing or out of date, answer **Yes** to rebuild.
- First start compiles shaders for the Windows graphics driver: expect several minutes of a slow or blank screen once.

## What is different from the Mac
- Xbox controllers work directly, rumble included. No extra script is needed (`pad_mode.py` is Mac-only).
- **Graphics: TURBO.** On Windows the game starts in the TURBO graphics profile: Lumen global illumination and
  reflections (hardware ray traced where the card supports it), virtual shadow maps, temporal super resolution,
  distance-field ambient occlusion, full-quality blur / bloom / reflections, doubled view distance, no frame cap.
  The GRAPHICS row in the menu switches between TURBO and STANDARD (the laptop profile the Mac uses); RENDER SCALE
  sets how many pixels are drawn. `play.bat -OgStandard` or `-OgTurbo` forces one. Nanite is not used: the meshes
  were imported without it.
- Saved scores and settings live in `ue\OgDrive\Saved\OgProfile.txt` and are per machine (not in git).

## If the first build fails
The C++ has only been compiled with Apple's clang. MSVC is stricter about a few things; typical fixes are a missing
`#include`, or a "declaration hides previous local declaration" warning treated as an error (rename the inner
variable). The source is in `ue\OgDrive\Source\OgSim`. Paste the first error to Claude Code on either machine.

## Not in the repository
- The original downloaded car mods (`ue/SourceArt/Cars/_raw`) and the intermediate FBX/texture files. They are only
  needed to re-import a car; the imported cars themselves are in `ue/OgDrive/Content/Og/Cars`.
- The repository is private because the car models are converted from other people's mods. Keep it private.
