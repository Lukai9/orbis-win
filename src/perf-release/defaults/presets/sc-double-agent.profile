; Tom Clancy's Splinter Cell Double Agent (Ubisoft Connect / Steam): SCDA-Offline/System/SplinterCell4.exe.
; "menu.unr -ll" is what the game's own launcher starts it with.
; Fixes (put next to the program, on unless switched off on the game's card):
;   orbispad (dinput8.dll + orbispad.ini): the pad as the Xbox 360 controller the game supports,
;     xinput1_1.dll passing the game's XInput 1.1 calls to Wine's XInput;
;   ThirteenAG's WidescreenFix (msacm32.dll/msvfw32.dll ASI loader, scripts/), 1920x1080;
;   DSOAL (dsound.dll + dsoal-aldrv.dll, OpenAL Soft) for the game's sound;
;   SplinterCell4.ini SimpleShader/SimpleEffect=True: the full shaders draw water wrong on the PS4.
[application]
arguments=menu.unr -ll
dll_overrides=d3d8,d3d9,d3d10core,d3d11,dxgi=n;dinput8=n,b;msacm32,msvfw32,dsound=n,b;xinput1_1=n,b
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
; SplinterCell4.exe is not marked for no-execute memory, so Wine would make all of its memory
; executable, which on the PS4 runs the flexible memory out during mission loads.
env=PW_PS4_FORCE_EXEC=0
env=PW_PS4_GUEST_SAMPLER=1
env=PW_VK_ASYNC=1
