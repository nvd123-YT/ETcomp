# E-T---The-Extra-Terrestrial-Recomp (Native Recompilation)


This repository contains generated native C++ blocks and a standalone SDL3 game launcher. It does not require Atari 2600 Recomp to be installed at runtime.

## ROM file is required at first launch

The original ROM file and its raw bytes are not included or embedded. Before starting gameplay, choose your own legally obtained raw .a26, .bin, or .rom dump in the launcher's Game ROM tab. The launcher verifies the exact cartridge size, reset vector, and SHA-256 for this native build. Only the matching ROM revision can run. The selected path is saved in local preferences; the ROM itself is never copied into the project.

Expected ROM SHA-256: e9539483b4f51853888cc5db075eb0155bbb2e6c016a3e6eadd6f19fc1fa0947

## Build a native executable

Requirements: CMake 3.24+, a C++20 compiler/toolchain, Git, and internet access for the first configure when pinned dependencies are not already installed. The project fetches pinned SDL3 and Dear ImGui versions when suitable installed packages are not available.

Open a terminal in this exported project folder and run:

~~~sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
~~~

The build compiles the generated game, runtime, and launcher into a native executable for the current host. Start it with:

- Linux: ./build/game-launcher
- macOS: open build/game-launcher.app
- Windows with the standard Visual Studio generator: build/Release/game-launcher.exe

To stage an installable application separately, run:

~~~sh
cmake --install build --config Release --prefix dist
~~~

The installed launcher is dist/bin/game-launcher on Linux, dist/bin/game-launcher.exe on Windows, and dist/game-launcher.app on macOS.

## Controls

- Joystick 1: arrow keys + Space; joystick 2: WASD + F.
- Keyboard keys and gamepad buttons are remappable in Options (Escape).
- Paddles: default keyboard J/L, I/K, keypad 4/6 and 8/2; four gamepad axes are independently mappable.
- F2 resets; F3 toggles performance diagnostics; F5 starts/stops input recording; F6 replays the last saved input session; F7 quick-saves; F8 loads the selected save slot; hold F9 to rewind; F10 toggles the live joystick/paddle input monitor; F11 toggles fullscreen; F12 captures a BMP screenshot.
- Escape opens Options after a verified ROM is loaded. Configure game speed (0.25x–4x), joystick analog deadzone, paddle-axis inversion, pause-on-focus-loss, auto-save/resume, live input overlay, and performance diagnostics.
- The Controls tab has a live joystick/paddle tester. Session recordings and screenshots are stored in this game's local application-data folder.
- Fast-forward and slow motion automatically mute audio to prevent an audio queue from falling behind game speed.
- The HUD keeps RESET, MODE, both player difficulty switches, COLOR/B&W, save/load, PAUSE/RESUME, and SHOT controls available while playing. Graphics controls include brightness, contrast, saturation, palette presets, scanline strength, and phosphor persistence.
- Auto-save/resume periodically writes a separate checksummed state while playing (60 seconds by default), saves again on exit, and restores it next launch without touching the ten manual save slots. Session events are written to logs/game.log.
- Screenshots are stored in the game's application-data screenshots folder; the last recorded input session is saved as last-session.rpl. Each exported title has its own settings, screenshots, replay, save slots, rewind buffer, logs, and playtime. Save states are checksummed and tied to the exported game's ROM identity.

## RecompLauncher and automatic releases

The included recomplauncher.json requests the matching user-owned ROM and passes it directly to the launcher. RecompLauncher stores this game's settings, manual and automatic saves, screenshots, and logs in its dedicated data folder. Its game page exposes display mode, output resolutions from 320 x 240 through 3840 x 2160 4K and 7680 x 4320 8K, nearest-neighbour integer upscaling from 1x to 20x or automatic maximum-fit, scaling/filter, speed, palette, audio, volume, CRT effects, brightness/contrast/saturation, controller deadzone, rewind length, turbo fire, phosphor persistence, performance/input overlays, and auto-resume settings. The game image keeps its correct 4:3 geometry; the optional 16:9 dashboard uses the unused side area instead of stretching the pixels. Fullscreen follows the monitor's active display mode.

The included .github/workflows/build.yml is configured for this project name and repository. Pushing this project to its own main branch builds and tests Linux x86_64, Apple Silicon macOS, and Windows x64, then publishes versioned releases: v1.0 initially, followed by automatic minor increments. The release contains a Linux AppImage and tarball, macOS DMG and ZIP, Windows EXE and ZIP, and SHA-256 checksums. Pull requests build/test all platforms without publishing a release.

## Compatibility note

A successful build confirms that the generated source and launcher compile; it does not certify full gameplay compatibility. Generated native blocks are used whenever available; unresolved dynamic targets, including routines executed from RIOT RAM, use the bundled reference CPU one instruction at a time before native dispatch is retried. Fallback paths are slower and still require real-game validation. Test the actual game, expected controller, graphics, sound, reset behavior, and sustained play.

## Distribution notice

Generated native game code can still be derived from copyrighted games. Only publish this repository when you hold the necessary distribution rights.
