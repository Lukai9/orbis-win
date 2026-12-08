# orbis-win perf

An unofficial performance build of [orbis-win](https://github.com/plastikman/orbis-win) for PS4 that runs *Splinter Cell: Conviction* and *Splinter Cell: Blacklist* (PC versions) at about 30 FPS. It installs as its own apps, next to the official orbis-win.

Tested on a PS4 Pro with GoldHEN.

**Download:** [Releases](https://github.com/Lukai9/orbis-win/releases).

Based on [orbis-win](https://github.com/plastikman/orbis-win) by plastikman. The original orbis-win README is in [ORIGINAL-README.md](ORIGINAL-README.md).

**Why this build exists:** neither game runs at all on the official orbis-win release. Getting them to start took fixes for crashes, hangs and the controller (the fix packs). Even then, performance was terrible: Blacklist's gear screen ran at 14-16 FPS and gameplay in both games stayed under 20 FPS. This build makes both games start and run at around 30 FPS.

> **Bring your own game.** Nothing from the games is included here: no game files, no installers, no DRM files. You need your own PC copy of the game.
>
> **Ubisoft Connect versions don't work at the moment.** They need the Ubisoft Connect client running alongside the game, and orbis-win can't yet run a second Windows program next to a game. Your copy has to be one that starts on its own, without Ubisoft Connect.

## What you need

- A PS4 with [GoldHEN](https://github.com/GoldHEN/GoldHEN), with its FTP server on. Turn on Boost Mode (Settings > System).
- A **Linux PC or virtual machine**, once per game, to make the game's Wine prefix (see step 2).
- Your own PC copy of the game.
- For Blacklist: `d3dx9_43.dll` and `d3dcompiler_43.dll` from Microsoft's DirectX runtime. They come with the game's DirectX redistributable and aren't included here.

## Downloads

From the [Releases](https://github.com/Lukai9/orbis-win/releases) page. Pick the app(s) you want; you can install any combination:

| File | App on the PS4 | What it does |
|---|---|---|
| `IV0000-GLDS10110_00-GLDS101100000000.pkg` | **orbis-win perf** | The full app: a menu with all your games. |
| `IV0000-GLDS10102_00-GLDS101020000000.pkg` | **Tom Clancy's Splinter Cell: Conviction** | Starts Conviction directly, with its own icon, background and loading screen. |
| `IV0000-GLDS10101_00-GLDS101010000000.pkg` | **Tom Clancy's Splinter Cell: Blacklist** | Starts Blacklist directly, with its own icon, background and loading screen. |
| `orbis-win-perf-fixes.zip` | | The game fix files (needed for both games). |

Each app is about 520 MB, because every PS4 app carries its own copy of Wine. All of them share the same games and settings in `/data/prospero-win`.

## Setup, step by step

### Step 1: Install the app

Copy the `.pkg` file(s) you chose to the PS4 and install them with GoldHEN's Package Installer.

### Step 2: Make the game's prefix on a Linux PC

A Wine *prefix* is a small Windows installation for one game. The PS4 can't create one itself, because that needs Wine's setup program (`wineboot`), and the PS4 app can't start other programs. So you make the prefix on a Linux PC or VM, put the game into it there, and then copy the whole prefix to the PS4. **Copying only the game folder to the PS4 is not enough.**

Follow orbis-win's guide: **[Make the game's prefix on a PC](https://github.com/plastikman/orbis-win/blob/main/docs/INSTALLING-GAMES.md#step-2-make-the-games-prefix-on-a-pc)**. A prefix made for the official orbis-win works with orbis-win perf.

Use these names and paths, so the app finds the game without editing anything:

| Game | Prefix name | Put the game inside the prefix so that this file exists |
|---|---|---|
| Conviction | `sc-conviction` | `drive_c/Program Files (x86)/Ubisoft/Ubisoft Game Launcher/games/Splinter Cell Conviction/src/system/Conviction_game.exe` |
| Blacklist | `sc-blacklist` | `drive_c/Program Files (x86)/Ubisoft/Ubisoft Game Launcher/games/Splinter Cell - Blacklist/src/SYSTEM/Blacklist_game.exe` |

The names must match exactly, including spaces and capitals.

### Step 3: Add the fix files

Unzip `orbis-win-perf-fixes.zip`. Copy everything from the game's fix folder (except `README.md` and `source`) into the folder that holds the game's exe, inside the prefix:
- Conviction: `SC-Conviction-orbis-win-fix/` into `.../Splinter Cell Conviction/src/system/`
- Blacklist: `SC-Blacklist-orbis-win-fix/` into `.../Splinter Cell - Blacklist/src/SYSTEM/` (and add the two DirectX files there)

It's easiest to do this on the PC, before step 4.

### Step 4: Copy the prefix to the PS4

Copy the whole prefix folder over FTP (GoldHEN FTP, port 2121) to:
- Conviction: `/data/prospero-win/prefixes/sc-conviction/`
- Blacklist: `/data/prospero-win/prefixes/sc-blacklist/`

The folder must contain `drive_c`, `system.reg`, `user.reg` and the rest of the prefix. orbis-win's guide shows how: [Copy the prefix to the console](https://github.com/plastikman/orbis-win/blob/main/docs/INSTALLING-GAMES.md#step-3-copy-the-prefix-and-profile-to-the-console). You can skip the profile part of it: these apps write the game profiles themselves.

### Step 5: Play

Start **orbis-win perf** and pick the game, or start the game's own app. On first start, the app writes its settings and the game profiles to `/data/prospero-win`. Files that already exist there are never overwritten. The first start of a game takes longer.

**If the game doesn't show up or doesn't start:** the logs in `/data/prospero-win/logs/` say why. See orbis-win's [Troubleshooting](https://github.com/plastikman/orbis-win/blob/main/docs/INSTALLING-GAMES.md#troubleshooting).

## Game notes

- The **controller** works as an Xbox 360 pad. The touchpad moves the mouse, and R3 is the right mouse button.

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
- **Launcher:** first-start setup (settings, profiles, loading screens), per-game apps, the `WINE_LARGE_ADDRESS_AWARE` profile setting (Conviction's 4 GB mode without patching the exe), and the update check points at this fork.
- **Game fix packs:** per-game proxy DLL with crash, controller and hang fixes; tuned DXVK 2.6.2; see each folder's README for details.

## Thanks

Big thanks to [plastikman](https://github.com/plastikman) for creating [orbis-win](https://github.com/plastikman/orbis-win) and bringing Wine to the PS4. This build would not exist without that work. Thanks also to [mpereiraesaa](https://github.com/mpereiraesaa) for [prospero-win](https://github.com/mpereiraesaa/prospero-win), the PS5 Windows runtime that orbis-win is built on. Further work on Wine for PS4 now happens in [OrbisDesk](https://github.com/jl-casella/OrbisDesk).

Thanks also to the [Wine](https://www.winehq.org/), [DXVK](https://github.com/doitsujin/dxvk) and [Mesa](https://www.mesa3d.org/) projects.

## Source and license

orbis-win and Wine are LGPL-2.1-or-later; DXVK is zlib-licensed. Full source for this build is in this repository: [src/wine-trees](src/wine-trees), [src/mesa-trees](src/mesa-trees), [src/prospero-win-trees](src/prospero-win-trees) and [scripts/perf-release](scripts/perf-release). The fix packs include their own source.

This is not an official orbis-win release. Please report problems here, not to the orbis-win developers.
