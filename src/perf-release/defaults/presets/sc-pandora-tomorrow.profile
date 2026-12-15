; Tom Clancy's Splinter Cell Pandora Tomorrow (Ubisoft Connect / Steam): system/SplinterCell2.exe.
; -LANGUAGE=int starts the game itself (without it, it starts Ubisoft's launcher and quits).
; Fixes (put next to the program, on unless switched off on the game's card):
;   orbispad (dinput8.dll + orbispad.ini): the pad as the DirectInput joystick the game reads,
;     with its pad settings in SplinterCell2.ini / SplinterCell2User.ini (ini.txt);
;   ThirteenAG's WidescreenFix (msacm32.dll/msvfw32.dll ASI loader, scripts/, update/), 1920x1080;
;   orbis-win's offline stand-in for upc_r2_loader.dll (Ubisoft Connect).
; Pad: sticks move/look, A jump, B crouch, X interact, Y scope, LB/RB gadgets, LT/RT alt fire/fire,
; Back OPSAT, L3 reset camera, R3 reload, d-pad zoom/vision; Back+X rate of fire, Back+Y hold breath,
; Back+Start (Options) quick save; Start (Options) menu; touchpad click whistle.
[application]
arguments=-LANGUAGE=int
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
mouse_speed=1200
touchpad=mouse_left
create=f5

[runtime]
cpu=native
thread_scheduling=true

[debug]
env=PW_PS4_GUEST_SAMPLER=1
env=PW_VK_ASYNC=1
