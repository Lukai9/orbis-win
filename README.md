# orbis-win perf

An unofficial performance build of [orbis-win](https://github.com/plastikman/orbis-win) for PS4. It runs Windows PC games from a plain game folder. You add a game in the app, pick its program and press Play. Since 1.2.0 all six PC Splinter Cells run: *Splinter Cell*, *Pandora Tomorrow*, *Chaos Theory*, *Double Agent*, *Conviction* and *Blacklist*, including the Ubisoft Connect versions. 1.3.0 brings a redesigned launcher and experimental frame generation. It installs as its own app, next to the official orbis-win.

Tested on a PS4 Pro with GoldHEN.

**Download:** [Releases](https://github.com/Lukai9/orbis-win/releases).

Based on [orbis-win](https://github.com/plastikman/orbis-win) by plastikman. The original orbis-win README is in [ORIGINAL-README.md](ORIGINAL-README.md).

**Why this build exists:** neither Conviction nor Blacklist runs at all on the official orbis-win release. Getting them to start took fixes for crashes, hangs and the controller. Even then, performance was terrible: Blacklist's gear screen ran at 14-16 FPS and gameplay in both games stayed under 20 FPS. This build makes both games start and run at around 30 FPS. Since 1.1.0 it also sets games up by itself: no Linux PC, no prefix to build, no fix files to copy.

> **Bring your own game.** Nothing from the games is included here: no game files, no installers. You need your own PC copy of the game.
>
> **Ubisoft Connect versions work** without the Ubisoft Connect client: the app puts offline stand-ins for Ubisoft's launcher libraries in place, and savegames are kept on the console. Games bought on Epic that install through Ubisoft Connect are the same copies (tested with Pandora Tomorrow). Steam versions haven't been tested yet.

## What you need

- A PS4 with [GoldHEN](https://github.com/GoldHEN/GoldHEN), with its FTP server on. Turn on Boost Mode (Settings > System).
- Your own PC copy of the game, installed on a PC so you can copy its folder.

## Download

One file from the [Releases](https://github.com/Lukai9/orbis-win/releases) page:

| File | App on the PS4 |
|---|---|
| `IV0000-GLDS10110_00-GLDS101100000000.pkg` | **orbis-win perf** |

## Setup

### Step 1: Install the app

Copy the `.pkg` to the PS4 and install it with GoldHEN's Package Installer. Updating from an earlier version? Just install over it. Your games and saves in `/data` stay where they are.

### Step 2: Copy the game folder

Copy the game's **whole** folder from your PC to `/data/WindowsGames/` on the PS4 over FTP (GoldHEN FTP, port 2121). Copy the game's own folder, not the store's folder above it, and leave nothing out: Blacklist, for example, needs its `redist` folder. For Ubisoft Connect the folders are in `C:\Program Files (x86)\Ubisoft\Ubisoft Game Launcher\games\`:

| Game | On your PC (Ubisoft Connect) | On the PS4 |
|---|---|---|
| Splinter Cell | `...\games\Tom Clancy's Splinter Cell` | `/data/WindowsGames/Tom Clancy's Splinter Cell` |
| Pandora Tomorrow | `...\games\Splinter Cell Pandora Tomorrow` | `/data/WindowsGames/Splinter Cell Pandora Tomorrow` |
| Chaos Theory | `...\games\Splinter Cell Chaos Theory` | `/data/WindowsGames/Splinter Cell Chaos Theory` |
| Double Agent | `...\games\Splinter Cell Double Agent` | `/data/WindowsGames/Splinter Cell Double Agent` |
| Conviction | `...\games\Splinter Cell Conviction` | `/data/WindowsGames/Splinter Cell Conviction` |
| Blacklist | `...\games\Splinter Cell - Blacklist` | `/data/WindowsGames/Splinter Cell - Blacklist` |

The folder name on the PS4 can be anything. Inside Windows, `/data/WindowsGames` shows up as `C:\Games`.

### Step 3: Add the game

Start **orbis-win perf** and choose **Add game**:

1. Pick the game's folder.
2. Pick the program. The most likely one is at the top; installers and uninstallers are at the bottom.
3. Choose the settings and confirm.

The app writes the game's profile and sets up its Windows prefix from a template. You don't need a Linux PC for this.

**Known games get a tuned preset automatically,** with their controls, settings and fixes:

| Program | Game |
|---|---|
| `SplinterCell.exe` | Splinter Cell (2002), also with the EnhancedSC mod |
| `SplinterCell2.exe` | Splinter Cell: Pandora Tomorrow |
| `splintercell3.exe` | Splinter Cell: Chaos Theory |
| `SplinterCell4.exe` | Splinter Cell: Double Agent (in `SCDA-Offline\System`) |
| `Conviction_game.exe` | Splinter Cell: Conviction |
| `Blacklist_game.exe` | Splinter Cell: Blacklist |

Every other game gets the same performance defaults the Splinter Cells use: DXVK, async rendering and the native 32-bit CPU path.

**Fixes switch:** for known games the app puts tested files next to the game's program every time the game starts, and keeps any original of yours as `*.orbis-win-backup`. Some games also get a few settings in their own ini files (for example the controller in Pandora Tomorrow), and Blacklist gets Microsoft's `d3dx9_43.dll` and `d3dcompiler_43.dll` unpacked from the DirectX cabinets in its own `redist` folder. Turn the switch off to put your originals back.

### Step 4: Play

Pick the game and press Play. The first start of a game takes longer.

**Home screen tiles:** you can put any added game on the PS4 Home screen as its own tile, with box art and a loading screen, and start it from there. A small tile helper does the setup. You can remove it in Settings.

**Game art:** the app fetches each game's art from the LaunchBox Games Database (Steam if it finds nothing there). To pick other art, open the game's quick menu and choose **Change art**: you can choose the tile and the background picture and crop, fit or stretch them.

**Settings > Display:**

- **Frame generation** (experimental, off by default): makes a picture between every two frames, so a game at 30 FPS is shown at 60. Motion looks smoother, but there is some ghosting around the character when the camera turns, and it looks best where the game holds 30 FPS. While it's on, every picture waits for vsync.
- **Overlay:** the FPS counter in the top left corner.

**If a game doesn't start:** in Settings, turn the log on and type your PC's address as the log server, or look in `/data/prospero-win/logs/`. See orbis-win's [Troubleshooting](https://github.com/plastikman/orbis-win/blob/main/docs/INSTALLING-GAMES.md#troubleshooting).

## Game notes

- **Splinter Cell (2002):** the PC game has no gamepad support, so the controller sends its keyboard and mouse keys:
  - Left stick moves; right stick looks. In menus the right stick moves the pointer and R2 clicks.
  - R2 fire, L2 alt fire.
  - Cross interact, Triangle jump, Circle crouch, Square reload.
  - L1 back to wall, R1 quick inventory, R3 scope, L3 rate of fire.
  - D-pad up/down walk faster/slower, d-pad left/right gadgets.
  - Options inventory and menu, Create quicksave.
- **EnhancedSC** (the community mod for Splinter Cell) works too. It isn't included: install it into your Splinter Cell folder yourself. The app answers its check for a newer Visual C++ runtime.
- **Pandora Tomorrow, Chaos Theory and Double Agent** run at 1920x1080 with [ThirteenAG's WidescreenFix](https://github.com/ThirteenAG/WidescreenFixesPack).
- **Pandora Tomorrow:** the pad is read as a joystick, and the on-screen hints show pad buttons:
  - Sticks move and look, Cross jump, Circle crouch, Square interact, Triangle scope.
  - L1/R1 gadgets, L2/R2 alt fire/fire, L3 reset camera, R3 reload, d-pad zoom and vision modes.
  - Share OPSAT; Share+Square rate of fire, Share+Triangle hold breath, Share+Options quick save.
  - Options menu, touchpad click whistle.
- **Chaos Theory:** the pad works as the original Xbox controller the game's console layout is made for. The PC menus have no "back" button on the pad: Options sends Escape.
- **Double Agent:** the pad works as an Xbox 360 controller.
- **Double Agent** runs with the game's simple shaders: with the full ones, the water surface in the first mission is drawn wrong on the PS4. Its sound goes through [DSOAL](https://github.com/kcat/dsoal) and OpenAL Soft.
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
- Conviction still starts new profiles with the controller off (see Game notes).
- Double Agent always uses its simple shaders (see Game notes).
- Steam versions of the games haven't been tested.
- Frame generation (experimental) leaves some ghosting around the character when the camera turns, and motion is less even when the game drops below 30 FPS.
- Once orbis-win perf has written the Conviction profile, the **official** orbis-win app no longer lists Conviction. The profile turns on Conviction's 4 GB mode with a setting the official app doesn't know. Play Conviction with orbis-win perf or its own app.

## What's changed compared to official orbis-win

- **Vulkan calls are batched and replayed on a separate thread** (`PW_VK_ASYNC=1` in the profiles), with cheaper paths in winevulkan, ntdll and libvulkan for 32-bit games.
- **Adaptive flip:** vsync when a frame is ready in time, otherwise flip immediately, so there's no hard 30 FPS cap.
- **Wine fixes:**
  - Older 32-bit games without the no-execute flag (Chaos Theory, Double Agent) no longer run the console's executable memory out, which caused lost sound and voices, failed saves, black rendering and crashes (`PW_PS4_FORCE_EXEC=0` in their presets).
  - Blacklist's video player no longer crashes at cutscenes.
  - A game asking for its folder in another spelling (`c:\games\...`) finds it.
- **Frame generation** (experimental): [MihawkGen](https://github.com/mihawk-99/PS5_MihawkGen)'s neural frame generation, built into the Vulkan driver, switched on in Settings.
- **Launcher (1.3.0 redesign):** big tiles, a quick menu per game, settings in categories, its own on-screen keyboard, the left stick in menus, art from the LaunchBox Games Database with an art editor, a clock and play time per game.
- **Launcher:** Add game (template prefix, presets per known game, the Fixes switch), Home screen tiles with Steam art, the `WINE_LARGE_ADDRESS_AWARE` profile setting (Conviction's 4 GB mode without patching the exe), mouse wheel bindings, and the update check points at this fork. Game fixes can now also set ini values, registry values in the prefix, and unpack DLLs from a game's own redistributable cabinets.
- **Ubisoft Connect:** offline stand-ins for `uplay_r1.dll`, `ubiorbitapi_r2.dll` and Pandora Tomorrow's `upc_r2_loader.dll`, with local savegames.
- **Game fixes** (built into the app): a per-game proxy DLL with crash, controller and hang fixes for Conviction and Blacklist; orbispad, which presents the PS4 pad as the pad each older game expects; ThirteenAG's WidescreenFix; DSOAL for Double Agent; and a tuned DXVK 2.6.2. Splinter Cell (2002) uses DXVK's Direct3D 8.

## Thanks

Big thanks to [plastikman](https://github.com/plastikman) for creating [orbis-win](https://github.com/plastikman/orbis-win) and bringing Wine to the PS4. This build would not exist without that work. Thanks also to [mpereiraesaa](https://github.com/mpereiraesaa) for [prospero-win](https://github.com/mpereiraesaa/prospero-win), the PS5 Windows runtime that orbis-win is built on. Further work on Wine for PS4 now happens in [OrbisDesk](https://github.com/jl-casella/OrbisDesk), whose Ubisoft launcher stand-ins the ones here are based on.

Thanks also to the [Wine](https://www.winehq.org/), [DXVK](https://github.com/doitsujin/dxvk) and [Mesa](https://www.mesa3d.org/) projects, to [ThirteenAG](https://github.com/ThirteenAG) for the WidescreenFixesPack and Ultimate ASI Loader, to [kcat](https://github.com/kcat) for DSOAL and OpenAL Soft, to Stuart Caie for libmspack, to Mihawk for [MihawkGen](https://github.com/mihawk-99/PS5_MihawkGen), to Sean Barrett for the stb libraries, and to the [Inter](https://github.com/rsms/inter) font's authors.

## Source and license

orbis-win and Wine are LGPL-2.1-or-later; DXVK is zlib-licensed. MihawkGen is GPL-3.0-or-later, so the Vulkan driver it is linked into (`libvulkan.prx`) is distributed under the GPL 3.0 as a whole. Full source for this build is in this repository: [src/wine-trees](src/wine-trees), [src/mesa-trees](src/mesa-trees), [src/prospero-win-trees](src/prospero-win-trees) and [scripts/perf-release](scripts/perf-release) (presets in [src/perf-release](src/perf-release), the game add-ons in [src/game-addons](src/game-addons)). Third-party licences are listed in `THIRD-PARTY-NOTICES.txt` in the package.

This is not an official orbis-win release. Please report problems here, not to the orbis-win developers.
