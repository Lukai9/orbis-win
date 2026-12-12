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
