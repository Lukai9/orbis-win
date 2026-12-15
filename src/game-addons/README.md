# Game add-ons

Windows DLLs that orbis-win's Add game fixes put next to a game's program
(`defaults/fixes/<preset>` in the package) or into the prefix
(`defaults/ubisoft`). All are 32-bit, built with mingw-w64 (`i686-w64-mingw32-gcc`).

| Folder | Package file | Games | License |
| --- | --- | --- | --- |
| `orbispad/` | `dinput8.dll` + `orbispad.ini` | Pandora Tomorrow, Chaos Theory, Double Agent | LGPL-2.1-or-later |
| `blacklist-dinput8/` | `dinput8.dll` | Blacklist | LGPL-2.1-or-later |
| `xinput1_1/` | `xinput1_1.dll` | Double Agent | LGPL-2.1-or-later |
| `ubisoft-standins/` | `uplay_r1.dll`, `ubiorbitapi_r2.dll` (prefix), `upc_r2_loader.dll` (Pandora Tomorrow) | Ubisoft Connect builds | GPL-3.0-or-later (from OrbisDesk; parts MIT, `AC2-Orbit-MIT.txt`) |

## orbispad

orbis-win's controller layer for DirectInput 8 games: a `dinput8.dll` that
forwards to the system's and adds one virtual joystick fed from XInput (the PS4
pad on orbis-win), described by `orbispad.ini` (device name and IDs, axes,
buttons, stick dead zones and curves, pad-to-key combinations). `presets/` has
the shipped `orbispad.ini` of each game.

    i686-w64-mingw32-gcc -O2 -Wall -Wno-unused-function -shared -static-libgcc -o dinput8.dll orbispad.c orbispad.def -ldxguid -luuid -lm

## blacklist-dinput8

Splinter Cell Blacklist's proxy: adapter and drive list fixes, a virtual Xbox
360 pad, the thread and wake-up fixes, and local savegames for the Ubisoft
Connect build (the program otherwise saves through the Ubisoft launcher).

    i686-w64-mingw32-gcc -DSETFIX -DNEGCACHE -DTHREADS -DTHREADFIX -O2 -Wall -Wno-unused-function -Wno-return-type -shared dinput8.c dinput8.def -ldxguid -luuid -ladvapi32 -lole32 -liphlpapi -static-libgcc -Wl,--enable-stdcall-fixup -o dinput8.dll

## xinput1_1

Double Agent imports XInput 1.1; this forwards every export to `xinput1_3.dll`.

    i686-w64-mingw32-gcc -O2 -Wall -Wextra -shared -nostartfiles -Wl,-e,_DllMain@12 xinput1_1.c xinput1_1.def -lkernel32 -o xinput1_1.dll

## ubisoft-standins

Offline stand-ins for the Ubisoft launcher's libraries, so a game installed
from Ubisoft Connect (or Steam / Epic, which install the Ubisoft build) starts
without the launcher: `uplay_r1.dll` (loaded by `uplay_r1_loader.dll`),
`ubiorbitapi_r2.dll` (Conviction, including the in-game connection pings it
expects answers to) and `upc_r2_loader.dll` (Pandora Tomorrow). They do not
contact Ubisoft. orbis-win puts the first two in the prefix's
`C:\Program Files (x86)\Ubisoft\Ubisoft Game Launcher` and points
`HKLM\Software\Ubisoft\Launcher InstallDir` there. Derived from OrbisDesk's
Ubisoft stand-ins (GPL-3.0-or-later).

    i686-w64-mingw32-gcc -O2 -Wall -Wextra -shared -static-libgcc -Wl,--no-insert-timestamp uplay_r1.c ubi_common.c uplay_r1.def -o uplay_r1.dll
    i686-w64-mingw32-gcc -O2 -Wall -Wextra -shared -static-libgcc -Wl,--no-insert-timestamp orbit_r2.c ubi_common.c orbit_r2.def -o ubiorbitapi_r2.dll
    i686-w64-mingw32-gcc -O2 -Wall -shared -static-libgcc upc_r2/upc_r2_loader.c -o upc_r2_loader.dll
