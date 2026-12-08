#!/bin/bash
# release: official v0.0.8 uroot + verified runtime tree + tested launcher -> GLDS10110 "orbis-win perf"
set -euo pipefail
ROOT=~/owsrc/orbis-win; BUNDLE=$ROOT/sdk/orbis-sdk-v1
TID=${TID:-GLDS10110}; TITLE=${TITLE:-orbis-win perf}
S=~/owsrc/release/pkg/stage; OUT=~/owsrc/release/pkg/out
rm -rf ~/owsrc/release/pkg; mkdir -p $S $OUT
cp -a ~/owsrc/official/v008/uroot/. $S/
rm -rf $S/sce_sys $S/win
cp -a ~/owsrc/release/runtime-clean/win $S/win
X=$S/win/wine/lib/wine/x86_64-unix
for f in $X/*.prx; do n=$(basename $f); [ -f $S/sce_module/$n ] && cp $f $S/sce_module/$n && echo "sce_module/$n <- runtime"; done
cp ~/owsrc/pkgout/app/pkg-stage/eboot.bin $S/eboot.bin
cp ~/owsrc/release/launcher/relocated_wine_app.clean.prx $S/sce_module/relocated_wine_app.prx
cp -r ~/owsrc/release/defaults $S/defaults
EXTRA=()
while IFS= read -r -d "" f; do rel=${f#$S/}; [ "$rel" = eboot.bin ] && continue; EXTRA+=(--extra "$f:$rel"); done < <(find $S -type f -print0)
export OO_PS4_TOOLCHAIN=$BUNDLE/sdk PS4_PKGTOOL_OPENSSL_LIB=$HOME/.cache/orbis-ports/openssl11/lib
"$BUNDLE/orbis-compat/scripts/ps4/make-pkg.sh" --eboot $S/eboot.bin --out-dir $OUT --icon $HOME/owsrc/release/icon0.png --title-id $TID --title "$TITLE" --version ${PKGVER:-01.00} "${EXTRA[@]}" > ~/owsrc/release/pkg/make-pkg.log 2>&1
ls -la $OUT/*.pkg
