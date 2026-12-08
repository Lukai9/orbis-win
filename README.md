# orbis-win perf

An unofficial performance build of [orbis-win](https://github.com/plastikman/orbis-win) for PS4 that runs *Splinter Cell: Conviction* and *Splinter Cell: Blacklist* (PC versions) at about 30 FPS. It installs as its own app, **orbis-win perf**, next to the official orbis-win.

Tested on a PS4 Pro with GoldHEN. Turn on Boost Mode (Settings > System).

**Download:** [Releases](https://github.com/Lukai9/orbis-win/releases): the `.pkg` and `orbis-win-perf-fixes.zip` (game fix files).

Based on [orbis-win](https://github.com/plastikman/orbis-win) by plastikman. The original orbis-win README is in [ORIGINAL-README.md](ORIGINAL-README.md).

## Setup

> **Bring your own game.** Nothing from the games is included here: no game files, no installers, no DRM files. You need your own PC copy of the game.
>
> **Ubisoft Connect versions don't work at the moment.** They need the Ubisoft Connect client running alongside the game, and orbis-win can't yet run a second Windows program next to a game. Your copy has to be one that starts on its own, without Ubisoft Connect.

**1. Install the app.** Copy `IV0000-GLDS10110_00-GLDS101100000000.pkg` to the PS4 and install it with GoldHEN's Package Installer.

**2. Copy your game over FTP** (GoldHEN FTP, port 2121) to:

| Game | Copy the game folder so that this path exists |
|---|---|
| Conviction | `/data/prospero-win/prefixes/sc-conviction/drive_c/Program Files (x86)/Ubisoft/Ubisoft Game Launcher/games/Splinter Cell Conviction/src/system/Conviction_game.exe` |
| Blacklist | `/data/prospero-win/prefixes/sc-blacklist/drive_c/Program Files (x86)/Ubisoft/Ubisoft Game Launcher/games/Splinter Cell - Blacklist/src/SYSTEM/Blacklist_game.exe` |

Create any folders that don't exist yet. The names must match exactly, including spaces and capitals.

**3. Copy the fix files.** Unzip `orbis-win-perf-fixes.zip`. Copy everything from the game's fix folder (except `README.md` and `source`) into the same folder as the game's exe:
- Conviction: `SC-Conviction-orbis-win-fix/` into `.../src/system/`
- Blacklist: `SC-Blacklist-orbis-win-fix/` into `.../src/SYSTEM/`

**4. Start orbis-win perf** and pick the game. The first start of a game takes longer while it sets up.

That's all. The app sets up its own settings and the game list the first time it starts.

## Game notes

- **Blacklist needs `d3dx9_43.dll` and `d3dcompiler_43.dll`** in `src/SYSTEM`. These are Microsoft DirectX files, so they aren't included here. They come with the game's DirectX redistributable.
- The **controller** works as an Xbox 360 pad. The touchpad moves the mouse, and R3 is the right mouse button.

## Results (PS4 Pro, Boost Mode)

| Scene | Official orbis-win 0.0.8 | orbis-win perf |
|---|---|---|
| Blacklist, gear-select screen | ~14-16 FPS | 27+ FPS |
| Conviction / Blacklist, heavy gameplay | under 20 FPS | ~29-30 FPS |
| Very dense views, max settings | | ~20 FPS (limited by the game itself) |

## Known issues

- Short hitches the first time a new area or effect appears (shader compiles). They don't repeat.
- Shutting down or restarting the PS4 after playing can hang; then you have to pull the plug.

## What's changed compared to official orbis-win

- **Vulkan calls are batched and replayed on a separate thread** (`PW_VK_ASYNC=1` in the profiles), with cheaper paths in winevulkan, ntdll and libvulkan for 32-bit games.
- **Adaptive flip:** vsync when a frame is ready in time, otherwise flip immediately, so there's no hard 30 FPS cap.
- **Launcher:** first-start setup, the `WINE_LARGE_ADDRESS_AWARE` profile setting (Conviction's 4 GB mode without patching the exe), and the update check points at this fork.
- **Game fix packs:** per-game proxy DLL with crash, controller and hang fixes; tuned DXVK 2.6.2; see each folder's README for details.

The app uses the same `/data/prospero-win` folder as the official orbis-win, so both apps see the same games. Files that already exist there are never overwritten.

## Thanks

Big thanks to [plastikman](https://github.com/plastikman) for creating [orbis-win](https://github.com/plastikman/orbis-win) and bringing Wine to the PS4. This build would not exist without that work. Further work on Wine for PS4 now happens in [OrbisDesk](https://github.com/jl-casella/OrbisDesk).

Thanks also to the [Wine](https://www.winehq.org/), [DXVK](https://github.com/doitsujin/dxvk) and [Mesa](https://www.mesa3d.org/) projects.

## Source and license

orbis-win and Wine are LGPL-2.1-or-later; DXVK is zlib-licensed. Full source for this build is in this repository: [src/wine-trees](src/wine-trees), [src/mesa-trees](src/mesa-trees), [src/prospero-win-trees](src/prospero-win-trees) and [scripts/perf-release](scripts/perf-release). The fix packs include their own source.

This is not an official orbis-win release. Please report problems here, not to the orbis-win developers.
