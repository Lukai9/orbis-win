set -euo pipefail
# release-110.sh: orbis-win 1.1.0 (GLDS10110), as released. Needs the v1.0.1 stage, the template prefix, tile
# licences, dxvk 2.6.2, the game fixes in ~/owsrc/addgame-fixes and the emutls-fixed ws2_32 (scrub110) and
# wowprospero modules (see README.md in this folder).
cd ~/owsrc; RS=~/owsrc/orbis-win/src/perf-release
VER=1.1.0 BID=GLDS10110-1.1.0 bash ~/owsrc/orbis-win/scripts/perf-release/release-launcher.sh ~/owsrc/build110 2>&1 | tail -1
grep -i 'undefined\|error' ~/owsrc/build110/link.log | head -5 || true
ROOT=~/owsrc/orbis-win; BUNDLE=$ROOT/sdk/orbis-sdk-v1
export OO_PS4_TOOLCHAIN=$BUNDLE/sdk PS4_PKGTOOL_OPENSSL_LIB=$HOME/.cache/orbis-ports/openssl11/lib
R=~/owsrc/release/v110; S=$R/stage; O=$R/out
rm -rf $S $O; mkdir -p $O
cp -a ~/owsrc/release/v101/GLDS10110/out/pkg-stage $S
rm -rf $S/sce_sys $S/pkg.gp4 $S/pkg-build.log
cp ~/owsrc/build110/relocated_wine_app.prx $S/sce_module/relocated_wine_app.prx
# emutls-fixed modules (ws2_32 scrubbed of the build path)
P=$ROOT/prospero-win/.deps/wine-ps5/prx
for d in sce_module win/wine/lib/wine/x86_64-unix; do
  cp ~/owsrc/release/scrub110/b/ws2_32.prx $S/$d/ws2_32.prx
  cp $P/sce_module/wowprospero.prx $S/$d/wowprospero.prx
done
cp ~/owsrc/template-prefix/prefix-template.tar $S/defaults/prefix-template.tar
mkdir -p $S/defaults/tile $S/defaults/tile-art && cp ~/owsrc/tile-forwarder/build/eboot.bin $S/defaults/tile/eboot.bin && cp ~/owsrc/tile-lic/licenses.bin $S/defaults/tile/licenses.bin && cp ~/owsrc/tile-helper/build/eboot.bin $S/defaults/tile/helper.bin
mkdir -p $S/defaults/dxvk && cp -r ~/owsrc/dxvk-release/dxvk-2.6.2/x32 ~/owsrc/dxvk-release/dxvk-2.6.2/x64 $S/defaults/dxvk/ && cp ~/dxvk-2.6.2/LICENSE $S/defaults/dxvk/LICENSE
mkdir -p $S/defaults/fixes && cp -r ~/owsrc/addgame-fixes/sc-blacklist ~/owsrc/addgame-fixes/sc-conviction ~/owsrc/addgame-fixes/sc1 $S/defaults/fixes/
rm -rf $S/defaults/profiles; mkdir -p $S/defaults/presets && cp $RS/defaults/presets/*.profile $S/defaults/presets/
for g in sc-blacklist sc-conviction; do mkdir -p $S/defaults/tile-art/$g; cp ~/owsrc/release/shortcut-assets/$g/icon0.png ~/owsrc/release/shortcut-assets/$g/pic1.png $S/defaults/tile-art/$g/; done
mkdir -p $S/licenses && cp $RS/THIRD-PARTY-NOTICES.txt $S/THIRD-PARTY-NOTICES.txt && cp $ROOT/LICENSE $S/licenses/LGPL-2.1.txt && cp $ROOT/LICENSES/MIT.txt $S/licenses/MIT.txt
echo "--- leak scan"
grep -rlaF "$HOME/" $S | sed "s/^/PATH LEAK: /" || true
LP=${LEAK_PATTERNS:-$HOME/.config/orbis-win/leak-patterns.txt}
[ -f "$LP" ] && { grep -rlai -f "$LP" $S | sed "s/^/PII: /" || true; } || echo "no $LP: personal-data scan skipped"
grep -rlaw "$(id -un)" $S | sed "s/^/WORD user name: /" || true
grep -rlaF 'Lukai9' $S | sed "s/^/Lukai9 (update URL expected): /" || true
echo "--- modules"; sha256sum $S/sce_module/{ws2_32,wowprospero,relocated_wine_app,ntdll,winevulkan}.prx 2>/dev/null | cut -c1-12,65-
ls $S/defaults $S/defaults/presets $S/defaults/fixes
EXTRA=()
while IFS= read -r -d "" f; do rel=${f#$S/}; [ "$rel" = eboot.bin ] && continue; EXTRA+=(--extra "$f:$rel"); done < <(find $S -type f -print0)
echo extras $((${#EXTRA[@]}/2))
"$BUNDLE/orbis-compat/scripts/ps4/make-pkg.sh" --eboot $S/eboot.bin --out-dir $O --icon ~/owsrc/release/icon0.png --title-id GLDS10110 --title "orbis-win perf" --version 01.10 "${EXTRA[@]}" > $R/make-pkg.log 2>&1 || { tail -5 $R/make-pkg.log; exit 1; }
ls -l $O/IV0000-*.pkg; sha256sum $O/IV0000-*.pkg
