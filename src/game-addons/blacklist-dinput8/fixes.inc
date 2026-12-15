#include <iphlpapi.h>
static void *iat_hook_in(HMODULE mod, const char *dllname, const char *fn, void *newfn)
{
    BYTE *base = (BYTE *)mod;
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    IMAGE_DATA_DIRECTORY *dir = &nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    IMAGE_IMPORT_DESCRIPTOR *d;
    if (!dir->VirtualAddress) return NULL;
    for (d = (IMAGE_IMPORT_DESCRIPTOR *)(base + dir->VirtualAddress); d->Name; d++) {
        IMAGE_THUNK_DATA *names, *iat;
        if (lstrcmpiA((char *)(base + d->Name), dllname)) continue;
        names = (IMAGE_THUNK_DATA *)(base + (d->OriginalFirstThunk ? d->OriginalFirstThunk : d->FirstThunk));
        iat = (IMAGE_THUNK_DATA *)(base + d->FirstThunk);
        for (; names->u1.AddressOfData; names++, iat++) {
            DWORD old; void *orig;
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal)) continue;
            if (lstrcmpA((char *)((IMAGE_IMPORT_BY_NAME *)(base + names->u1.AddressOfData))->Name, fn)) continue;
            orig = (void *)iat->u1.Function;
            if (!VirtualProtect(&iat->u1.Function, sizeof(void *), PAGE_READWRITE, &old)) return NULL;
            iat->u1.Function = (DWORD_PTR)newfn;
            VirtualProtect(&iat->u1.Function, sizeof(void *), old, &old);
            return orig;
        }
    }
    return NULL;
}
static void *iat_hook(const char *dllname, const char *fn, void *newfn)
{
    return iat_hook_in(GetModuleHandleA(NULL), dllname, fn, newfn);
}
/* =================================================== 1. GetAdaptersInfo */
typedef DWORD (WINAPI *pGAI)(PIP_ADAPTER_INFO, PULONG);
static pGAI real_gai;
static DWORD WINAPI my_GetAdaptersInfo(PIP_ADAPTER_INFO buf, PULONG size)
{
    ULONG in = size ? *size : 0;
    DWORD r = real_gai ? real_gai(buf, size) : ERROR_NOT_SUPPORTED;
    if (!size || r == ERROR_SUCCESS) return r;
    if (!buf || in < sizeof(IP_ADAPTER_INFO)) {
        if (*size < sizeof(IP_ADAPTER_INFO)) *size = sizeof(IP_ADAPTER_INFO);
        return ERROR_BUFFER_OVERFLOW;
    }
    memset(buf, 0, in);                   /* one empty adapter, Next = NULL */
    return ERROR_SUCCESS;
}
/* =================================================== 3. drive list */
typedef DWORD (WINAPI *pGLDS)(DWORD, LPSTR);
typedef UINT (WINAPI *pGDT)(LPCSTR);
static pGLDS real_glds;
static pGDT real_gdt;
static DWORD WINAPI my_GetLogicalDriveStringsA(DWORD n, LPSTR b)
{
    DWORD r = real_glds(n, b);
    if (r) return r;
    if (b && n >= 5) { memcpy(b, "C:\\\0\0", 5); return 4; }
    return 5;                                     /* required buffer size */
}
static UINT WINAPI my_GetDriveTypeA(LPCSTR p)
{
    UINT r = real_gdt(p);
    if (p && (p[0] | 0x20) == 'c' && p[1] == ':' && r != DRIVE_FIXED) r = DRIVE_FIXED;
    return r;
}

typedef DWORD (WINAPI *pGLDSW)(DWORD, LPWSTR);
typedef UINT (WINAPI *pGDTW)(LPCWSTR);
static pGLDSW real_gldsw; static pGDTW real_gdtw;
static DWORD WINAPI my_GetLogicalDriveStringsW(DWORD n, LPWSTR b)
{
    DWORD r = real_gldsw(n, b);
    if (r) return r;
    if (b && n >= 5) { memcpy(b, L"C:\\0\0", 5 * sizeof(WCHAR)); return 4; }
    return 5;
}
static UINT WINAPI my_GetDriveTypeW(LPCWSTR p)
{
    UINT r = real_gdtw(p);
    if (p && (p[0] | 0x20) == 'c' && p[1] == ':' && r != DRIVE_FIXED) r = DRIVE_FIXED;
    return r;
}
static void install_fixes(void)
{
    real_gai   = (pGAI)iat_hook("iphlpapi.dll", "GetAdaptersInfo", my_GetAdaptersInfo);
    real_glds  = (pGLDS)iat_hook("kernel32.dll", "GetLogicalDriveStringsA", my_GetLogicalDriveStringsA);
    real_gdt   = (pGDT)iat_hook("kernel32.dll", "GetDriveTypeA", my_GetDriveTypeA);
    real_gldsw = (pGLDSW)iat_hook("kernel32.dll", "GetLogicalDriveStringsW", my_GetLogicalDriveStringsW);
    real_gdtw  = (pGDTW)iat_hook("kernel32.dll", "GetDriveTypeW", my_GetDriveTypeW);
    lg("fixes: GetAdaptersInfo=%d drivesA=%d/%d drivesW=%d/%d", !!real_gai, !!real_glds, !!real_gdt, !!real_gldsw, !!real_gdtw);
}
