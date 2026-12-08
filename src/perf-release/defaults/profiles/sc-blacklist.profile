[application]
id=sc-blacklist
name=Splinter Cell Blacklist
executable=C:\Program Files (x86)\Ubisoft\Ubisoft Game Launcher\games\Splinter Cell - Blacklist\src\SYSTEM\Blacklist_game.exe
working_directory=C:\Program Files (x86)\Ubisoft\Ubisoft Game Launcher\games\Splinter Cell - Blacklist\src\SYSTEM
arguments=
dll_overrides=d3d8,d3d9,d3d10core,d3d11,dxgi=n;d3dx9_43,d3dcompiler_43=n;wbemprox=d;dinput8=n,b
prefix=sc-blacklist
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
env=MESA_SHADER_CACHE_DIR=/data/prospero-win/mesa-cache
env=PW_VK_ASYNC=1
