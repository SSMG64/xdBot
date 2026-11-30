<p align="center">
  <img src="logo.png" alt="xdBot logo" width="160">
</p>

<h1 align="center">xdBot</h1>

<p align="center">
  A simple, free botting tool for Geometry Dash, built on <a href="https://geode-sdk.org">Geode</a> and intended for showcases.
</p>

This repository is a fork of [ZiLko/xdBot](https://github.com/ZiLko/xdBot).

## Features

- Macro recording and playback with three accuracy modes: Vanilla, Input Fixes and Frame Fixes
- Macro saving and loading system, plus macro auto saving
- Macro Repair for macros recorded on older versions of xdBot
- Practice Fixes
- Basic ClickBot and Auto Clicker
- Renderer
- Noclip, Safe Mode, Instant Respawn, No Respawn Flash and No Death Effect
- Seed Modifier
- Show Trajectory
- Layout Mode
- Speedhack and TPS bypass
- Frame Stepper
- Lock Delta

## Requirements

| | |
|---|---|
| Geometry Dash | 2.2081 |
| Geode | 5.11.2 |
| Platforms | Windows, macOS, Android, iOS (the renderer is not available on iOS) |

Optional mods:

- [Eclipse Menu](https://geode-sdk.org/mods/eclipse.eclipse-menu) 1.9.4, the last release for GD 2.2081: when installed, xdBot's TPS bypass works together with Eclipse's TPS bypass.
- [FFmpeg API](https://geode-sdk.org/mods/eclipse.ffmpeg-api): required for rendering on macOS and Android, and usable on Windows too. On Windows you can alternatively point the `ffmpeg.exe Path` setting at an FFmpeg build.

## Installation

Download the `.geode` file for your platform from a build of this repository and put it in the `geode/mods` folder of your Geometry Dash install, then restart the game. To build it yourself, see [Building](#building).

## Usage

1. Open the menu with the Open Menu keybind or the button in the pause menu.
2. Turn on the `Record` toggle and finish a practice run of the level.
3. Turn on the `Play` toggle and enter the level to play the macro back.

Default keybinds (all rebindable in the mod settings):

| Action | Keybind |
|---|---|
| Open menu | Alt+F |
| Record | Alt+G |
| Play | Alt+H |
| Speedhack | Alt+S |
| Noclip | Alt+N |
| Frame stepper | Alt+C |
| Step frame | V |
| Backstep frame | Shift+V |
| Show trajectory | Alt+T |
| Render | Alt+P |

xdBot will not record, play or render while Click Between Steps is enabled in the Geometry Dash settings, and the CBF mod has to be disabled to render.

## Macros

New macros are saved as `.gdr2` by default. The default format can be changed in the mod settings:

| Format | Extension |
|---|---|
| GDR2 | `.gdr2` |
| GDR | `.gdr` |
| JSON | `.gdr.json` |

Loading is backwards compatible. GDR2 files are read natively, and everything else goes through xdBot's legacy macro reader and the [GDR converter](https://github.com/maxnut/GDR-converter), so macros from older xdBot versions and other bots keep working. Legacy `.xd` macros are converted to `.gdr2` when imported. Macros recorded before GD 2.2081 can still be played.

### Macro Repair

When you load a macro recorded on an xdBot version older than 2.6.0, xdBot asks whether it should check and test the macro for errors and repair them. Version 2.6.0 removed 2 delay frames, so older macros can desync or die in noclip.

Choosing Check does this:

1. Cleans up the macro file: inputs out of order, duplicate inputs, releases without a press, inputs with an invalid button and broken frame fixes are fixed.
2. If the level the macro was recorded on is open (normal mode, not practice mode), replays the macro at high speed with several frame shifts and keeps the first shift that gets through the whole macro. The game restarts the level for each run, and a death during a test run only ends that run.
3. Saves the result over the original file in the same format and keeps the original next to it as `name.gdr2.v2.5.0.bak`. Rename the backup to get the original back.

A macro is only marked as compatible with the current version after a test run got through it. If no level is open, only the cleanup is saved and loading the macro again inside its level runs the timing test. If a shift helps but still does not get through the macro, xdBot asks before applying it. The prompt can be turned off with the Offer Macro Repair setting.

On Windows, macOS and Android, macros, auto saves and renders go to `macros`, `autosaves` and `renders` inside the game directory by default, and each location can be changed in the mod settings.

## Building

You need the [Geode SDK and CLI](https://docs.geode-sdk.org/getting-started/), CMake 3.21 or newer and a C++23 compiler for your target platform.

```sh
geode build
```

Make sure the `GEODE_SDK` environment variable points to your Geode SDK. CMake downloads [msgpack-for-matjson](https://github.com/prevter/msgpack-for-matjson), [sinaps](https://github.com/prevter/sinaps) and [GDR-converter](https://github.com/maxnut/GDR-converter) on the first configure. It also downloads the Eclipse Menu 1.9.4 package from the Geode index to read its API headers, which needs network access. The output is `zilko.xdbot.geode` in the build folder.

The GitHub Actions workflows in `.github/workflows` build for Windows, macOS, Android and iOS using [build-geode-mod](https://github.com/geode-sdk/build-geode-mod). They run on pushes to `main` and can be started manually with `workflow_dispatch`.

### Dependency versions in mod.json

Geode only accepts `>=version` or `*` for dependency versions. An upper bound such as `<=1.9.4` makes the loader reject the whole mod with an "Invalid Geode File" error, so keep dependencies as minimum versions.

A minimum version also makes the Geode CLI download the newest matching release at build time. Eclipse Menu 1.10 and newer target Geode v6 and GD 2.2091 and package their headers differently, so the Eclipse API headers are pinned separately: `CMakeLists.txt` downloads Eclipse Menu `ECLIPSE_API_VERSION` (1.9.4, the last release for GD 2.2081 and Geode v5) from the Geode index and adds it to the include path. Only change that version when moving to a newer Geode and GD target.

## Project layout

| Path | Contents |
|---|---|
| `src/core` | Bot state, hooks, macro conversion, incompatibility checks, updater |
| `src/gdr` | GDR and legacy macro formats |
| `src/hacks` | Clickbot, autoclicker, frame stepper, layout mode, TPS bypass, keybinds and other hacks |
| `src/practice_fixes` | Practice fixes and checkpoint handling |
| `src/repair` | Macro Repair: cleanup engine, trial planner and the load prompt and test flow |
| `src/renderer` | Level renderer and audio recording |
| `src/trajectory` | Trajectory preview |
| `src/ui` | Menu, macro, settings and in-game UI layers |
| `resources` | Default clickbot sounds and sprites |

## Credits

- [Zilko](https://github.com/ZiLko), original author of xdBot
- Viper, for letting xdBot use their Safe Mode implementation
- ReplayBot, whose open source code the renderer is based on
- CatXus and Aadam_yes, for testing the early Android versions
- [Eclipse Menu](https://geode-sdk.org/mods/eclipse.eclipse-menu), credited in the TPS bypass and assembler utilities
- [prevter](https://github.com/prevter) and [maxnut](https://github.com/maxnut) for the libraries xdBot builds on

## Links

- [Original repository](https://github.com/ZiLko/xdBot)
- [Community Discord](https://discord.gg/w6yvdzVzBd)
- [Support the original author on Ko-fi](https://ko-fi.com/zilko)
