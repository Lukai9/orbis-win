# prospero-win tree pin

| base | pin |
|---|---|
| `plastikman/prospero-win` `2450db76e9d9` (public) | see `prospero-win-HEAD.txt` |

The bundle holds the orbis-win perf commits on top of the base: the Vulkan batching overlay (async replay, faster PE batching), the release launcher, the per-game loading screens, and Add game with home-screen tiles, Steam art and per-game fixes (1.2.0: the Splinter Cell presets, ini/prefix/redist fixes, the Ubisoft stand-ins in the prefix, virtual links found under any spelling; 1.3.0: the redesigned launcher and the frame generation setting with MihawkGen).

    git clone https://github.com/plastikman/prospero-win.git prospero-win
    git -C prospero-win fetch ../src/prospero-win-trees/prospero-win-delta.bundle HEAD:refs/pins/prospero-win
    git -C prospero-win checkout "$(cat src/prospero-win-trees/prospero-win-HEAD.txt)"
