[application]
id=sc-conviction
name=Splinter Cell Conviction
executable=C:\Program Files (x86)\Ubisoft\Ubisoft Game Launcher\games\Splinter Cell Conviction\src\system\Conviction_game.exe
working_directory=C:\Program Files (x86)\Ubisoft\Ubisoft Game Launcher\games\Splinter Cell Conviction\src\system
arguments=-offline -offline_mode -nomassive
dll_overrides=d3d8,d3d9,d3d10core,d3d11,dxgi=n;wbemprox=d;dinput8=n,b
prefix=sc-conviction
runtime=wine-wow64
architecture=pe32
graphics=dxvk

[display]
desktop=1920x1080
scaling=fit

[input]
mouse=touchpad
mouse_speed=400
touchpad=mouse_left
r3=mouse_right
mode=xinput

[runtime]
cpu=native
thread_scheduling=true

[debug]
env=PW_PS4_GUEST_SAMPLER=1
env=PW_VK_ASYNC=1
env=WINE_LARGE_ADDRESS_AWARE=1
