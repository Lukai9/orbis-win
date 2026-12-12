#!/bin/bash
# addgame-pkg.sh: the orbis-win perf package with Add game (GLDS10110), as tested on the console.
# Needs the v1.0.1 stage, the template prefix, the tile licences (tools/tile-forwarder/make-licenses.sh),
# dxvk 2.6.2 and the game fixes in ~/owsrc (see README.md in this folder).
set -euo pipefail
cd ~/owsrc
VER=1.0.2 BID=GLDS10110-1.0.2-addgame-test bash release-launcher.sh ~/owsrc/addgame-build 2>&1 | tail -1
[ -s ~/owsrc/addgame-build/link.log ] && cat ~/owsrc/addgame-build/link.log | head
ROOT=~/owsrc/orbis-win; BUNDLE=$ROOT/sdk/orbis-sdk-v1
export OO_PS4_TOOLCHAIN=$BUNDLE/sdk PS4_PKGTOOL_OPENSSL_LIB=$HOME/.cache/orbis-ports/openssl11/lib
R=~/owsrc/release/addgame-test; S=$R/stage; O=$R/out
rm -rf $S $O; mkdir -p $O
cp -a ~/owsrc/release/v101/GLDS10110/out/pkg-stage $S
rm -rf $S/sce_sys $S/pkg.gp4 $S/pkg-build.log
cp ~/owsrc/addgame-build/relocated_wine_app.prx $S/sce_module/relocated_wine_app.prx
cp ~/owsrc/template-prefix/prefix-template.tar $S/defaults/prefix-template.tar
mkdir -p $S/defaults/tile $S/defaults/tile-art && bash ~/owsrc/orbis-win/prospero-win/tools/tile-forwarder/build.sh $S/defaults/tile >/dev/null && cp ~/owsrc/tile-lic/licenses.bin $S/defaults/tile/licenses.bin && bash ~/owsrc/orbis-win/prospero-win/tools/tile-helper/build.sh $S/defaults/tile >/dev/null
mkdir -p $S/defaults/dxvk && cp -r ~/owsrc/dxvk-release/dxvk-2.6.2/x32 ~/owsrc/dxvk-release/dxvk-2.6.2/x64 $S/defaults/dxvk/ && cp ~/dxvk-2.6.2/LICENSE $S/defaults/dxvk/LICENSE
mkdir -p $S/defaults/fixes && cp -r ~/owsrc/addgame-fixes/sc-blacklist ~/owsrc/addgame-fixes/sc-conviction $S/defaults/fixes/
for g in sc-blacklist sc-conviction; do mkdir -p $S/defaults/tile-art/$g; cp ~/owsrc/release/shortcut-assets/$g/icon0.png ~/owsrc/release/shortcut-assets/$g/pic1.png $S/defaults/tile-art/$g/; done
grep -rlaF "$HOME/" $S | head -3 | sed "s/^/PATH LEAK: /" || true
EXTRA=()
while IFS= read -r -d "" f; do rel=${f#$S/}; [ "$rel" = eboot.bin ] && continue; EXTRA+=(--extra "$f:$rel"); done < <(find $S -type f -print0)
echo extras $((${#EXTRA[@]}/2))
"$BUNDLE/orbis-compat/scripts/ps4/make-pkg.sh" --eboot $S/eboot.bin --out-dir $O --icon ~/owsrc/release/icon0.png --title-id GLDS10110 --title "orbis-win perf" --version 01.02 "${EXTRA[@]}" > $R/make-pkg.log 2>&1 || { tail -5 $R/make-pkg.log; exit 1; }
ls -l $O/IV0000-*.pkg; sha256sum $O/IV0000-*.pkg
