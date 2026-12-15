/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* upc_r2_loader.dll stand-in for orbis-win (personal testing).
 *
 * Splinter Cell Pandora Tomorrow (Ubisoft Connect build) imports only six UPC r2 calls
 * from upc_r2_loader.dll, all cdecl:
 *   UPC_Init(version, appid)             0 = ok (4 = "restart through the launcher")
 *   UPC_ContextCreate(version, settings) context pointer
 *   UPC_ApplicationIdGet(ctx, &str)      0 = ok
 *   UPC_EventNextPoll(ctx, event)        nonzero = no event; then the game calls UPC_Update
 *   UPC_Update(ctx)                      -4 = lost connection, the game shows a box and quits
 *   UPC_Uninit()
 * There is no Ubisoft Connect client on the console, so this answers "ok, no events". */
#include <windows.h>

#define UPC_RESULT_OK 0
#define UPC_RESULT_UNAVAILABLE (-5)

static int upc_context;
static const char upc_app_id[] = "orbis-win";

static void upc_log( const char *what )
{
    OutputDebugStringA( what );
}

__declspec(dllexport) int __cdecl UPC_Init( unsigned int version, int app_id )
{
    (void)version; (void)app_id;
    upc_log( "upc_r2 stand-in: UPC_Init\n" );
    return UPC_RESULT_OK;
}

__declspec(dllexport) void __cdecl UPC_Uninit( void )
{
}

__declspec(dllexport) void * __cdecl UPC_ContextCreate( unsigned int version, void *settings )
{
    (void)version; (void)settings;
    return &upc_context;
}

__declspec(dllexport) int __cdecl UPC_ContextFree( void *context )
{
    (void)context;
    return UPC_RESULT_OK;
}

__declspec(dllexport) int __cdecl UPC_Update( void *context )
{
    (void)context;
    return UPC_RESULT_OK;
}

__declspec(dllexport) int __cdecl UPC_EventNextPoll( void *context, void *event )
{
    (void)context; (void)event;
    return UPC_RESULT_UNAVAILABLE;
}

__declspec(dllexport) int __cdecl UPC_EventNextPeek( void *context, void *event )
{
    (void)context; (void)event;
    return UPC_RESULT_UNAVAILABLE;
}

__declspec(dllexport) int __cdecl UPC_ApplicationIdGet( void *context, const char **out )
{
    (void)context;
    if (out) *out = upc_app_id;
    return UPC_RESULT_OK;
}

__declspec(dllexport) int __cdecl UPC_IsInOfflineMode( void *context )
{
    (void)context;
    return 1;
}

BOOL WINAPI DllMain( HINSTANCE inst, DWORD reason, void *reserved )
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) DisableThreadLibraryCalls( inst );
    return TRUE;
}
