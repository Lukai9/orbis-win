# orbis-win perf

An unofficial performance build of [orbis-win](https://github.com/plastikman/orbis-win) for PS4. It runs Windows PC games from a plain game folder. You add a game in the app, pick its program and press Play. *Splinter Cell: Conviction* and *Splinter Cell: Blacklist* run at about 30 FPS, and *Splinter Cell* (2002) runs too. It installs as its own app, next to the official orbis-win.

Tested on a PS4 Pro with GoldHEN.

**Download:** [Releases](https://github.com/Lukai9/orbis-win/releases).

Based on [orbis-win](https://github.com/plastikman/orbis-win) by plastikman. The original orbis-win README is in [ORIGINAL-README.md](ORIGINAL-README.md).

**Why this build exists:** neither Conviction nor Blacklist runs at all on the official orbis-win release. Getting them to start took fixes for crashes, hangs and the controller. Even then, performance was terrible: Blacklist's gear screen ran at 14-16 FPS and gameplay in both games stayed under 20 FPS. This build makes both games start and run at around 30 FPS. Since 1.1.0 it also sets games up by itself: no Linux PC, no prefix to build, no fix files to copy.

> **Bring your own game.** Nothing from the games is included here: no game files, no installers, no DRM files. You need your own PC copy of the game.
>
> **Ubisoft Connect versions don't work at the moment.** They need the Ubisoft Connect client running alongside the game, and orbis-win can't yet run a second Windows program next to a game. Your copy has to be one that starts on its own, without Ubisoft Connect.

## What you need

- A PS4 with [GoldHEN](https://github.com/GoldHEN/GoldHEN), with its FTP server on. Turn on Boost Mode (Settings > System).
- Your own PC copy of the game, installed on a PC so you can copy its folder.
- For Blacklist: `d3dx9_43.dll` and `d3dcompiler_43.dll` from Microsoft's DirectX runtime in the game's `src/SYSTEM` folder. They come with the game's DirectX redistributable and aren't included here.

## Download

One file from the [Releases](https://github.com/Lukai9/orbis-win/releases) page:

| File | App on the PS4 |
|---|---|
| `IV0000-GLDS10110_00-GLDS101100000000.pkg` | **orbis-win perf** |

The separate Conviction and Blacklist apps and the fix zip from 1.0.x aren't needed anymore. Add game and Home screen tiles replace them.

## Setup

### Step 1: Install the app

Copy the `.pkg` to the PS4 and install it with GoldHEN's Package Installer. Updating from 1.0.x? Just install over it. Your games and saves in `/data` stay where they are.

### Step 2: Copy the game folder

Copy the game's whole folder from your PC to `/data/WindowsGames/` on the PS4 over FTP (GoldHEN FTP, port 2121). Copy the game's own folder, not the store's folder above it. For example:

| Game | On your PC (example) | On the PS4 |
|---|---|---|
| Splinter Cell (GOG) | `C:\GOG Games\Tom Clancys Splinter Cell` | `/data/WindowsGames/Tom Clancys Splinter Cell` |
| Conviction | `...\games\Splinter Cell Conviction` | `/data/WindowsGames/Splinter Cell Conviction` |
| Blacklist | `...\games\Splinter Cell - Blacklist` | `/data/WindowsGames/Splinter Cell - Blacklist` |

Inside Windows, this folder shows up as `C:\Games`.

### Step 3: Add the game

Start **orbis-win perf** and choose **Add game**:

1. Pick the game's folder.
2. Pick the program. The most likely one is at the top; installers and uninstallers are at the bottom.
3. Choose the settings and confirm.

The app writes the game's profile and sets up its Windows prefix from a template. You don't need a Linux PC for this anymore.

**Known games get a tuned preset automatically,** with their controls, settings and fixes:

| Program | Game |
|---|---|
| `SplinterCell.exe` | Splinter Cell (2002) |
| `Conviction_game.exe` | Splinter Cell: Conviction |
| `Blacklist_game.exe` | Splinter Cell: Blacklist |

Every other game gets the same performance defaults the Splinter Cells use: DXVK, async rendering and the native 32-bit CPU path.

**Fixes switch:** for known games the app puts tested DLLs next to the game's program, and keeps your originals as `*.orbis-win-backup`. Turn the switch off to put your originals back.

### Step 4: Play

Pick the game and press Play. The first start of a game takes longer.

**Home screen tiles:** you can put any added game on the PS4 Home screen as its own tile, with Steam artwork and a loading screen, and start it from there. A small tile helper does the setup. You can remove it in Settings.

**If a game doesn't start:** in Settings, turn the log on and type your PC's address as the log server, or look in `/data/prospero-win/logs/`. See orbis-win's [Troubleshooting](https://github.com/plastikman/orbis-win/blob/main/docs/INSTALLING-GAMES.md#troubleshooting).

## Game notes

- **Splinter Cell (2002):** the PC game has no gamepad support, so the controller sends its keyboard and mouse keys:
  - Left stick moves; right stick looks. In menus the right stick moves the pointer and R2 clicks.
  - R2 fire, L2 alt fire.
  - Cross interact, Triangle jump, Circle crouch, Square reload.
  - L1 back to wall, R1 quick inventory, R3 scope, L3 rate of fire.
  - D-pad up/down walk faster/slower, d-pad left/right gadgets.
  - Options inventory and menu, Create quicksave.
- **Conviction and Blacklist:** the controller works as an Xbox 360 pad. The touchpad moves the mouse, and R3 is the right mouse button.
- **Conviction** starts with keyboard and mouse. Open the game's settings once with the touchpad as a mouse and switch to the controller. If the game freezes at that moment, restart it and switch again.

## Results (PS4 Pro, Boost Mode)

Without the fix packs, neither game starts on official orbis-win. The left column is official orbis-win 0.0.8 with the fix packs added.

| Scene | Official orbis-win 0.0.8 + fix packs | orbis-win perf |
|---|---|---|
| Blacklist, gear-select screen | ~14-16 FPS | 27+ FPS |
| Conviction / Blacklist, heavy gameplay | under 20 FPS | ~29-30 FPS |
| Very dense views, max settings | | ~20 FPS (limited by the game itself) |

## Known issues

- Short hitches the first time a new area or effect appears (shader compiles). They don't repeat.
- Shutting down or restarting the PS4 after playing can hang; then you have to pull the plug.
- Once orbis-win perf has written the Conviction profile, the **official** orbis-win app no longer lists Conviction. The profile turns on Conviction's 4 GB mode with a setting the official app doesn't know. Play Conviction with orbis-win perf or its own app.

## What's changed compared to official orbis-win

- **Vulkan calls are batched and replayed on a separate thread** (`PW_VK_ASYNC=1` in the profiles), with cheaper paths in winevulkan, ntdll and libvulkan for 32-bit games.
- **Adaptive flip:** vsync when a frame is ready in time, otherwise flip immediately, so there's no hard 30 FPS cap.
- **Launcher:** Add game (template prefix, presets per known game, the Fixes switch), Home screen tiles with Steam art, the `WINE_LARGE_ADDRESS_AWARE` profile setting (Conviction's 4 GB mode without patching the exe), mouse wheel bindings, and the update check points at this fork.
- **Game fixes** (built into the app): per-game proxy DLL with crash, controller and hang fixes for Conviction and Blacklist, and a tuned DXVK 2.6.2. Splinter Cell (2002) uses DXVK's Direct3D 8.

## Thanks

Big thanks to [plastikman](https://github.com/plastikman) for creating [orbis-win](https://github.com/plastikman/orbis-win) and bringing Wine to the PS4. This build would not exist without that work. Thanks also to [mpereiraesaa](https://github.com/mpereiraesaa) for [prospero-win](https://github.com/mpereiraesaa/prospero-win), the PS5 Windows runtime that orbis-win is built on. Further work on Wine for PS4 now happens in [OrbisDesk](https://github.com/jl-casella/OrbisDesk).

Thanks also to the [Wine](https://www.winehq.org/), [DXVK](https://github.com/doitsujin/dxvk) and [Mesa](https://www.mesa3d.org/) projects.

## Source and license

orbis-win and Wine are LGPL-2.1-or-later; DXVK is zlib-licensed. Full source for this build is in this repository: [src/wine-trees](src/wine-trees), [src/mesa-trees](src/mesa-trees), [src/prospero-win-trees](src/prospero-win-trees) and [scripts/perf-release](scripts/perf-release) (presets in [src/perf-release](src/perf-release)). Third-party licences are listed in `THIRD-PARTY-NOTICES.txt` in the package.

This is not an official orbis-win release. Please report problems here, not to the orbis-win developers.
