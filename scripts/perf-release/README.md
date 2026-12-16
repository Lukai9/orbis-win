# orbis-win perf release scripts

How the orbis-win perf packages (GLDS10110, and the per-game GLDS10101 Blacklist / GLDS10102 Conviction) are put together. Source trees: `src/wine-trees`, `src/mesa-trees`, `src/prospero-win-trees` (restore them first, then build as usual with `scripts/prx-ps4.sh` and `scripts/radv-prx-ps4.sh`).

1. `release-launcher.sh <outdir>`: relinks the launcher (`relocated_wine_app.prx`) with the release switches: first-start defaults from `/app0/defaults`, no autostart hook, `WINE_LARGE_ADDRESS_AWARE` allowed in profiles, update check pointing at this fork.
2. `scrub-paths.sh`: replaces the build machine home path in the binaries with a same-length placeholder. PS4 modules are patched in their ELF and re-wrapped with create-fself, after checking that the unpatched re-wrap is byte-identical to the tested module.
3. `release-pkg.sh`: official orbis-win 0.0.8 payload with the rebuilt runtime, launcher, `src/perf-release/defaults` and `src/perf-release/icon0.png`.
4. `shortcut-release.sh <title-id> "<title>" <profile-id> <version>`: a per-game package. Relinks the launcher with `PW_FIXED_PROFILE` (starts that profile directly) and `PW_SEED_SPLASH` (copies the loading screen to `/data/prospero-win/splash` on first start), cleans the path the same way, and packs it with only that game's profile. The per-game artwork (icon, backgrounds, loading screen) is not in this repository.

The scripts use the maintainer layout under `~/owsrc`; adjust the paths at the top for another machine.

## 1.1.0

`release-110.sh` builds the released 1.1.0 package. Over the Add game build it adds:

- `src/perf-release/defaults/presets/`: the shipped presets (Blacklist, Conviction, Splinter Cell), read by Add game from `/app0/defaults/presets`.
- the Splinter Cell fix: DXVK 2.6.2's x32 `d3d8.dll` plus its licence in `~/owsrc/addgame-fixes/sc1` (`files.txt` lists `d3d8.dll`).
- `ws2_32.prx` and `wowprospero.prx` rebuilt without the emutls logging; ws2_32 with the build path replaced the way `scrub-paths.sh` does it.
- `THIRD-PARTY-NOTICES.txt` and `licenses/` (LGPL-2.1, MIT).
- `release-launcher.sh` now also recompiles `pw_game_card.c` and `pw_wine_display.c`, and makes the quiet Wine log (`-all,err+all`) the default.

## 1.2.0

`release-120.sh` builds the 1.2.0 package. Over 1.1.0 it adds:

- Wine's `ntdll.prx` with the case-insensitive lookup of virtual links (a game asking for `c:\games\...` finds the `Games` link), the build path replaced as `scrub-paths.sh` does it (`~/owsrc/release/scrub120`).
- Presets and fixes for Splinter Cell Pandora Tomorrow, Chaos Theory and Double Agent (`src/perf-release/defaults/presets`, fix folders in `~/owsrc/addgame-fixes`): orbispad, ThirteenAG's WidescreenFix, DSOAL (Double Agent), `xinput1_1.dll` (Double Agent), the `upc_r2_loader.dll` stand-in (Pandora Tomorrow). Fix folders may now hold files in subfolders and an `ini.txt` with settings for the game's own ini files (see `prospero-win/src/pw_game_fixes.h`).
- Blacklist's proxy with local savegames for the Ubisoft Connect build, its DXVK `d3d9.dll`, and `redist.txt`: at the start Microsoft's `d3dx9_43.dll` / `d3dcompiler_43.dll` are taken out of the game's own `redist/DirectX` cabinets (`prospero-win/src/pw_redist.c`, libmspack).
- `defaults/ubisoft`: the Ubisoft launcher stand-ins, put in the prefix with the registry key at a known game's start.
- `prefix.txt` in a fix folder: values set in prefix files before Wine starts (sc1: the Visual C++ runtime version EnhancedSC checks). `ini.txt` for Double Agent (`SimpleShader`/`SimpleEffect=True`: the full shaders draw water wrong) and Conviction (`m_bUseController=true` in `ProfileDefaultsPC.ini`; the game does not take it yet).
- `PW_PS4_FORCE_EXEC=0` first in the `[debug]` env of the Chaos Theory and Double Agent presets (no-NX 32-bit exes; the last env line of a profile can reach the game with a stray byte, and the switch wants exactly `0`). Double Agent's WidescreenFix ini has no game-ini sections, normal shadow/glow sizes and no console gamma.
- Wine (`src/wine-trees`, wine-ps5 `c2638deba8`): `PW_DATAFAULT` and `PW_FREERING` (Blacklist's Bink player at cutscenes) and the `PW_PS4_FORCE_EXEC` switch.
- The leak scan reads its personal patterns from `~/.config/orbis-win/leak-patterns.txt` (outside the repository).
- The sources of the add-on DLLs in `src/game-addons`, and their licences in `src/perf-release/licenses-120`.

## 1.3.0

`release-130.sh` builds the released 1.3.0 package (`LIBVULKAN=` names the libvulkan.prx to ship; default the one `scripts/radv-prx-ps4.sh` just linked). Over 1.2.0:

- the redesigned launcher (`release-launcher.sh` also compiles `pw_settings.c` and `pw_launcher_render.c`), with the Inter font in `defaults/fonts`.
- frame generation: `scripts/radv-prx-ps4.sh` links MihawkGen and `pw_framegen.cpp` into libvulkan.prx; `src/native/pw_vulkan_radv_ps4.c` routes the instance and device entry points through it. The same libvulkan.prx goes into `sce_module` and `win/wine/lib/wine/x86_64-unix`.
- `src/reloc-wine-app/stub.c`: with `-DPW_DEV_PRX=<path>` (test builds only) the eboot loads a launcher module from the data folder first. The release eboot is built without it and is unchanged.
