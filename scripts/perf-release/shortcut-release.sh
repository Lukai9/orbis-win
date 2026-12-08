#!/bin/bash
# shortcut-release.sh <title-id> "<title>" <profile-id> <version> : single-game orbis-win perf package.
# Launcher: release switches + PW_FIXED_PROFILE + PW_SEED_SPLASH; path cleanup with identity proof;
# payload = official v0.0.8 uroot + cleaned perf runtime + defaults (radv.env, this profile, this splash).
set -euo pipefail
TID=$1; TITLE=$2; PROF=$3; VER=$4
ROOT=~/owsrc/orbis-win; BUNDLE=$ROOT/sdk/orbis-sdk-v1; OO=$BUNDLE/sdk; export OO_PS4_TOOLCHAIN=$OO
W=~/owsrc/release/shortcut/$TID; rm -rf $W; mkdir -p $W
A=~/owsrc/release/shortcut-assets/$PROF
ASSET="IV0000-${TID}_00-${TID}0000000.pkg"
BID="$TID-1.0.0-orbis-win-perf-$PROF" ASSET="$ASSET" LAUNCHER_DEFS="-DPW_SEED_SPLASH -DPW_FIXED_PROFILE=\"$PROF\"" \
  ~/owsrc/release-launcher.sh $W/launcher > $W/launcher.log 2>&1
L=$W/launcher; OLDP="$HOME/"; NEWP="/home/user/"
mkdir -p $W/scrub; cp $L/app.shared.elf $W/scrub/app.shared.elf
python3 -I - "$W/scrub/app.shared.elf" "$OLDP" "$NEWP" <<"PY"
import sys
p, a, b = sys.argv[1], sys.argv[2].encode(), sys.argv[3].encode(); assert len(a) == len(b)
d = open(p, "rb").read(); open(p, "wb").write(d.replace(a, b))
PY
wrap() { (cd "$(dirname "$2")" && $ROOT/scripts/create-fself-repro.sh $OO/bin/linux/create-fself -in "$1" -out "${2%.prx}.oelf" \
   -lib "$2" -libname relocated_wine_app.prx -ptype fake -library-path "$HOME/owsrc/pkgout/build/prx:$ROOT/build/ps4-wine-sdk:$OO/lib" > "${2%.prx}.log" 2>&1); }
mkdir -p $W/verify; cp $L/app.shared.elf $W/verify/app.shared.elf; wrap $W/verify/app.shared.elf $W/verify/relocated_wine_app.prx
cmp -s $W/verify/relocated_wine_app.prx $L/relocated_wine_app.prx || { echo "launcher re-wrap not identical"; exit 1; }
wrap $W/scrub/app.shared.elf $W/scrub/relocated_wine_app.prx
grep -qaF "$OLDP" $W/scrub/relocated_wine_app.prx && { echo "path still in launcher"; exit 1; }
S=$W/stage; mkdir -p $S
cp -a ~/owsrc/official/v008/uroot/. $S/; rm -rf $S/sce_sys $S/win
cp -a ~/owsrc/release/runtime-clean/win $S/win
for f in $S/win/wine/lib/wine/x86_64-unix/*.prx; do n=$(basename $f); [ -f $S/sce_module/$n ] && cp $f $S/sce_module/$n; done
cp ~/owsrc/pkgout/app/pkg-stage/eboot.bin $S/eboot.bin
cp $W/scrub/relocated_wine_app.prx $S/sce_module/relocated_wine_app.prx
mkdir -p $S/defaults/profiles $S/defaults/splash
cp ~/owsrc/release/defaults/radv.env $S/defaults/
cp ~/owsrc/release/defaults/profiles/$PROF.profile $S/defaults/profiles/
cp $A/$PROF.bgrx $S/defaults/splash/
EXTRA=(--extra "$A/pic0.png:sce_sys/pic0.png" --extra "$A/pic1.png:sce_sys/pic1.png")
while IFS= read -r -d "" f; do rel=${f#$S/}; [ "$rel" = eboot.bin ] && continue; EXTRA+=(--extra "$f:$rel"); done < <(find $S -type f -print0)
export PS4_PKGTOOL_OPENSSL_LIB=$HOME/.cache/orbis-ports/openssl11/lib
mkdir -p $W/out
"$BUNDLE/orbis-compat/scripts/ps4/make-pkg.sh" --eboot $S/eboot.bin --out-dir $W/out --icon "$A/icon0.png" \
  --title-id $TID --title "$TITLE" --version $VER "${EXTRA[@]}" > $W/make-pkg.log 2>&1 || { tail -20 $W/make-pkg.log; exit 1; }
echo "personal-path files in stage: $(grep -rlaF "$OLDP" $S | wc -l)"
ls -l $W/out/IV0000-*.pkg; sha256sum $W/out/IV0000-*.pkg | cut -c1-64
