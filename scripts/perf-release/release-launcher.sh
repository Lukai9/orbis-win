#!/bin/bash
# release-launcher.sh <outdir> : relocated_wine_app.prx for "orbis-win perf" (GLDS10110).
# = original pkgout/app-obj objects; wine64_main.c, pw_update_ps4.c, pw_game_profile.c recompiled with release switches.
set -euo pipefail
OUTD=$1
ROOT=~/owsrc/orbis-win; PW=$ROOT/prospero-win; OO=$ROOT/sdk/orbis-sdk-v1/sdk; CC=$ROOT/build/ps4-wine-sdk/bin/prospero-clang
export OO_PS4_TOOLCHAIN=$OO PW_ORBIS_COMPAT=$HOME/owsrc/orbis-compat
OLD=~/owsrc/pkgout/build/prx
BID="${BID:-GLDS10110-1.0.0-orbis-win-perf}"
REL=(-DPW_NO_AUTOSTART -DPW_SEED_DEFAULTS -DPW_SEED_DIR="\"/app0/defaults\"" -DPW_ALLOW_WINE_LAA -DPW_WINE64_DEBUG="\"-all,err+all\""
     -DPW_UPDATE_URL="\"https://api.github.com/repos/${FORK_REPO:-Lukai9/orbis-win}/releases/latest\""
     -DPW_UPDATE_SITE="\"github.com/${FORK_REPO:-Lukai9/orbis-win}\""
     -DPW_UPDATE_AGENT="\"orbis-win-perf\""
     -DPW_UPDATE_ASSET="\"${ASSET:-IV0000-GLDS10110_00-GLDS101100000000.pkg}\"" ${LAUNCHER_DEFS:-})
INC=(-I"$PW" -I"$PW/include" -I"$PW/src" -I"$PW/native" -I"$ROOT/src/native" -include "$PW/native/ps5log/ps5log_ps5_net.h")
COMMON=(-std=gnu11 -O2 -fPIC -DPW_RELEASE_VERSION="\"${VER:-1.0.0}\"" -DPW_BUILD_ID="\"$BID\"" -DPW_WINE64_WAIT_WATCHDOG=0 -DPW_WINE64_SERVER_DIRECT_OFF=0 -DPW_WINE64_HEAP_FLEXIBLE=0)
rm -rf "$OUTD"; mkdir -p "$OUTD/obj"
cp ~/owsrc/pkgout/app-obj/*.o "$OUTD/obj/"
"$CC" "${COMMON[@]}" "${REL[@]}" "${INC[@]}" -c "$PW/native/pw_update_ps4.c" -o "$OUTD/obj/native_pw_update_ps4.o"
"$CC" "${COMMON[@]}" "${REL[@]}" "${INC[@]}" -c "$PW/src/pw_game_profile.c" -o "$OUTD/obj/src_pw_game_profile.o"
"$CC" "${COMMON[@]}" "${REL[@]}" "${INC[@]}" -c "$PW/src/pw_settings.c" -o "$OUTD/obj/src_pw_settings.o"
"$CC" "${COMMON[@]}" "${REL[@]}" "${INC[@]}" -c "$PW/src/pw_add_game.c" -o "$OUTD/obj/src_pw_add_game.o"
"$CC" "${COMMON[@]}" "${REL[@]}" "${INC[@]}" -c "$PW/src/pw_tile.c" -o "$OUTD/obj/src_pw_tile.o"
"$CC" "${COMMON[@]}" "${REL[@]}" "${INC[@]}" -c "$PW/src/pw_game_fixes.c" -o "$OUTD/obj/src_pw_game_fixes.o"
"$CC" "${COMMON[@]}" "${REL[@]}" "${INC[@]}" -c "$PW/src/pw_redist.c" -o "$OUTD/obj/src_pw_redist.o"
for m in system cabd mszipd lzxd qtmd; do   # libmspack (LGPL 2.1), the cabinet reader for pw_redist.c
  "$CC" -std=gnu11 -O2 -fPIC -w -I"$PW/third_party/libmspack" -c "$PW/third_party/libmspack/$m.c" -o "$OUTD/obj/mspack_$m.o"
done
"$CC" "${COMMON[@]}" "${REL[@]}" "${INC[@]}" -c "$PW/src/pw_tile_art.c" -o "$OUTD/obj/src_pw_tile_art.o"
"$CC" "${COMMON[@]}" "${REL[@]}" "${INC[@]}" -c "$PW/src/pw_launcher_render.c" -o "$OUTD/obj/src_pw_launcher_render.o"
"$CC" "${COMMON[@]}" "${REL[@]}" "${INC[@]}" -c "$PW/native/pw_tile_ps4.c" -o "$OUTD/obj/native_pw_tile_ps4.o"
"$CC" "${COMMON[@]}" "${REL[@]}" "${INC[@]}" -c "$PW/src/pw_game_card.c" -o "$OUTD/obj/src_pw_game_card.o"
"$CC" "${COMMON[@]}" "${REL[@]}" "${INC[@]}" -c "$PW/native/pw_wine_display.c" -o "$OUTD/obj/native_pw_wine_display.o"
"$CC" "${COMMON[@]}" -DPW_RELOCATABLE_WINE "${REL[@]}" "${INC[@]}" -c "$PW/native/wine64_main.c" -o "$OUTD/native_wine64_main_reloc.o"
OBJS=(); for o in "$OUTD"/obj/*.o; do b=${o##*/}; [[ $b == pw_wine_prx.o || $b == native_wine64_main.o ]] && continue; OBJS+=("$o"); done
PAD=()
for try in 1 2; do
  "$CC" -shared -Wl,-Bsymbolic -Wl,-soname,relocated_wine_app.prx -Wl,--warn-unresolved-symbols -o "$OUTD/app.shared.elf" \
    "${OBJS[@]}" "$OUTD/native_wine64_main_reloc.o" "$OLD/app_entry.o" "$OLD/descriptor.o" "${PAD[@]}" \
    -lSceNet -lSceNetCtl -lSceAudioOut -lSceSystemService -lSceSysmodule -lSceGnmDriver -lSceVideoOut -lScePad -lSceUserService 2>"$OUTD/link.log"
  "$ROOT/scripts/create-fself-repro.sh" "$OO/bin/linux/create-fself" -in "$OUTD/app.shared.elf" -out "$OUTD/app.oelf" \
    -lib "$OUTD/relocated_wine_app.prx" -libname relocated_wine_app.prx -ptype fake \
    -library-path "$OLD:$ROOT/build/ps4-wine-sdk:$OO/lib" > "$OUTD/create-fself.log" 2>&1
  pad=$(python3 "$ROOT/scripts/bss-tail-pad.py" "$OUTD/app.shared.elf" "$OUTD/app.oelf")
  [ "$pad" = 0 ] && break
  printf "__attribute__((used, aligned(16))) char pw_app_bss_pad[%s];\n" "$pad" > "$OUTD/pad.c"
  "$CC" -std=gnu11 -O2 -fPIC -fno-common -c "$OUTD/pad.c" -o "$OUTD/pad.o"; PAD=("$OUTD/pad.o"); echo "bss pad $pad"
done
ls -l "$OUTD/relocated_wine_app.prx"
