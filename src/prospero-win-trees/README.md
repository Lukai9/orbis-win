# prospero-win tree pin

| base | pin |
|---|---|
| `plastikman/prospero-win` `2450db76e9d9` (public) | see `prospero-win-HEAD.txt` |

The bundle holds the orbis-win perf commits on top of the base: the Vulkan batching overlay (async replay, faster PE batching), the release launcher and the per-game loading screens.

    git clone https://github.com/plastikman/prospero-win.git prospero-win
    git -C prospero-win fetch ../src/prospero-win-trees/prospero-win-delta.bundle HEAD:refs/pins/prospero-win
    git -C prospero-win checkout "$(cat src/prospero-win-trees/prospero-win-HEAD.txt)"
