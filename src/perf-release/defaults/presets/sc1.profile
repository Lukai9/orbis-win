; Tom Clancy's Splinter Cell (2002, GOG/Steam/retail): SplinterCell.exe.
; DXVK 2.6.2 draws its Direct3D 8 (it has a built-in profile for this game that
; fixes the shadow buffer); the Fixes switch puts DXVK's d3d8.dll next to the
; program in place of GOG's own DirectX 8 wrapper (kept as a backup).
; The PC game reads only keyboard and mouse; the DualSense is mapped to its
; default keys (System/SplinterCellUser.ini).
[application]
arguments=
dll_overrides=d3d8,d3d9,d3d10core,d3d11,dxgi=n
runtime=wine-wow64
architecture=pe32
graphics=dxvk

[display]
desktop=1920x1080
scaling=fit

[input]
; left stick W A S D, right stick looks (mouse), R2 fire, L2 alt fire,
; Cross interact (Space), Triangle jump (Shift), Circle crouch (C),
; Square reload (R), L1 back to wall (Q), R1 quick inventory (F),
; R3 scope (E), L3 rate of fire (Z), d-pad up/down walk faster/slower
; (mouse wheel), d-pad left/right gadget keys 2/3, Options inventory and
; menu (Escape), Create quicksave (F5), touchpad Enter.
mode=keyboard
mouse=right_stick
mouse_speed=1200
keyboard_stick=left_stick
stick_deadzone=25
r2=mouse_left
l2=mouse_right
cross=space
triangle=shift
circle=c
square=r
l1=q
r1=f
r3=e
l3=z
up=wheel_up
down=wheel_down
left=2
right=3
options=escape
create=f5
touchpad=enter

[runtime]
cpu=native
thread_scheduling=true

[debug]
env=PW_PS4_GUEST_SAMPLER=1
env=PW_VK_ASYNC=1
