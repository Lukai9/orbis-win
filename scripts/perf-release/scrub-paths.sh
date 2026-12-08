#!/bin/bash
# Replace the build machine home path in release binaries with a same-length placeholder.
# ntdll: the tested build carried Wine version tag 58-gffb316bad6; the extra args restore it for the identity check.
# PS4 modules: patch the pre-fself ELF and re-wrap (after proving the unpatched re-wrap is byte-identical).
set -euo pipefail
# The build machine home folder ($HOME/) is replaced by a same-length placeholder.
OLDP="$HOME/"; NEWP="${SCRUB_TO:-/home/user/}"; [ ${#OLDP} -eq ${#NEWP} ] || { echo "SCRUB_TO must be ${#OLDP} characters, like $OLDP" >&2; exit 2; }
ROOT=~/owsrc/orbis-win; OO=$ROOT/sdk/orbis-sdk-v1/sdk; export OO_PS4_TOOLCHAIN=$OO
P=$ROOT/prospero-win/.deps/wine-ps5/prx
REL=~/owsrc/release/runtime/win/wine/lib/wine/x86_64-unix
W=~/owsrc/release/scrub; rm -rf $W; mkdir -p $W
OUTRT=~/owsrc/release/runtime-clean
rm -rf $OUTRT; cp -a ~/owsrc/release/runtime $OUTRT

swap() {  # same-length byte replacement in file $1 (old new pairs follow)
  python3 -I - "$@" <<'PY'
import sys
path = sys.argv[1]; data = open(path, "rb").read(); orig = data
pairs = sys.argv[2:]
for i in range(0, len(pairs), 2):
    a, b = pairs[i].encode(), pairs[i + 1].encode()
    assert len(a) == len(b)
    data = data.replace(a, b)
if data != orig:
    open(path, "wb").write(data)
PY
}

wrap() {  # elf out-prx libname libpath
  local d; d=$(dirname "$2")
  (cd "$d" && $ROOT/scripts/create-fself-repro.sh $OO/bin/linux/create-fself -in "$1" -out "${2%.prx}.oelf" \
     -lib "$2" -libname "$3" -ptype fake -library-path "$4" > "${2%.prx}.log" 2>&1)
}

mod() {  # name elf tested-prx libpath [extra old new ...]
  local m=$1 elf=$2 tested=$3 lp=$4; shift 4; local e; e=$(basename "$elf")
  mkdir -p $W/$m/a $W/$m/b
  cp "$elf" $W/$m/a/$e
  [ $# -gt 0 ] && swap $W/$m/a/$e "$@"
  wrap $W/$m/a/$e $W/$m/a/$m.prx $m.prx "$lp"
  cmp -s $W/$m/a/$m.prx "$tested" || { echo "$m: unpatched re-wrap NOT identical to tested, abort"; exit 1; }
  cp $W/$m/a/$e $W/$m/b/$e
  swap $W/$m/b/$e "$OLDP" "$NEWP"
  wrap $W/$m/b/$e $W/$m/b/$m.prx $m.prx "$lp"
  grep -qaF "$OLDP" $W/$m/b/$m.prx && { echo "$m: still contains path"; exit 1; }
  echo "$m: verified + cleaned ($(stat -c%s "$tested") -> $(stat -c%s $W/$m/b/$m.prx))"
}

mod ntdll $P/ntdll.shared.elf $REL/ntdll.prx "$P/stubs:$OO/lib" wine-11.17-59-geddec45fb9 wine-11.17-58-gffb316bad6
for m in win32u wineserver opengl32 ws2_32; do mod $m $P/$m.shared.elf $REL/$m.prx "$P/stubs:$OO/lib"; done
for m in ntdll win32u wineserver opengl32 ws2_32; do cp $W/$m/b/$m.prx $OUTRT/win/wine/lib/wine/x86_64-unix/$m.prx; done
mod relocated_wine_app ~/owsrc/release/launcher/app.shared.elf ~/owsrc/release/launcher/relocated_wine_app.prx \
    "$HOME/owsrc/pkgout/build/prx:$ROOT/build/ps4-wine-sdk:$OO/lib"
cp $W/relocated_wine_app/b/relocated_wine_app.prx ~/owsrc/release/launcher/relocated_wine_app.clean.prx

# Windows-side files: plain same-length replacement
n=0
while IFS= read -r f; do
  case $f in *.prx) continue ;; esac
  swap "$f" "$OLDP" "$NEWP"; n=$((n + 1))
done < <(grep -rlaF "$OLDP" $OUTRT)
echo "windows-side files cleaned: $n"
left=$(grep -rlaF "$OLDP" $OUTRT | wc -l)
echo "files still containing the build home path: $left"
