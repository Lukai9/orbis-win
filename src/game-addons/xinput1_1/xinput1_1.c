/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* xinput1_1.dll for orbis-win: every export forwarded to xinput1_3.dll
 * (see xinput1_1.def), where orbis-win's controller support lives.
 * Splinter Cell Double Agent's WinDrv.dll imports XINPUT1_1. */
#include <windows.h>

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) DisableThreadLibraryCalls(instance);
    return TRUE;
}
