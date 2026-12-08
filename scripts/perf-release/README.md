# orbis-win perf release scripts

How the orbis-win perf package (GLDS10110) is put together. Source trees: `src/wine-trees`, `src/mesa-trees`, `src/prospero-win-trees` (restore them first, then build as usual with `scripts/prx-ps4.sh` and `scripts/radv-prx-ps4.sh`).

1. `release-launcher.sh <outdir>`: relinks the launcher (`relocated_wine_app.prx`) with the release switches: first-start defaults from `/app0/defaults`, no autostart hook, `WINE_LARGE_ADDRESS_AWARE` allowed in profiles, update check pointing at this fork.
2. `scrub-paths.sh`: replaces the build machine home path in the binaries with a same-length placeholder. PS4 modules are patched in their ELF and re-wrapped with create-fself, after checking that the unpatched re-wrap is byte-identical to the tested module.
3. `release-pkg.sh`: official orbis-win 0.0.8 payload with the rebuilt runtime, launcher, `src/perf-release/defaults` and `src/perf-release/icon0.png`.

The scripts use the maintainer layout under `~/owsrc`; adjust the paths at the top for another machine.
