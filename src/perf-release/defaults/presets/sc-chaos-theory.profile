; Tom Clancy's Splinter Cell Chaos Theory (Ubisoft Connect / Steam): System/splintercell3.exe.
; Fixes (put next to the program, on unless switched off on the game's card):
;   orbispad (dinput8.dll + orbispad.ini): the pad as the original Xbox controller, which the
;     game's own console layout (Joysticks.ini) is made for;
;   ThirteenAG's WidescreenFix (msacm32.dll/msvfw32.dll ASI loader, scripts/), 1920x1080.
; Ubisoft Connect: orbis-win's offline stand-in for uplay_r1.dll (in the prefix's Ubisoft folder).
; The PC menus have no pad "back" button: Options sends Escape.
[application]
arguments=
dll_overrides=d3d8,d3d9,d3d10core,d3d11,dxgi=n;dinput8=n,b;msacm32,msvfw32=n,b
runtime=wine-wow64
architecture=pe32
graphics=dxvk

[display]
desktop=1920x1080
scaling=fit

[input]
mode=xinput
mouse=touchpad
mouse_speed=400
touchpad=mouse_left

[runtime]
cpu=native
thread_scheduling=true

[debug]
; splintercell3.exe is not marked for no-execute memory, so Wine would make all of its memory
; executable, which on the PS4 runs the flexible memory out in missions (lost voices, saves fail).
env=PW_PS4_FORCE_EXEC=0
env=PW_PS4_GUEST_SAMPLER=1
env=PW_VK_ASYNC=1
