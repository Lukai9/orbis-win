/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* dinput8.dll proxy for Splinter Cell Blacklist on orbis-win (own build with the
 * thread-cap and lost-wakeup fixes) - SLIM. Only what the runtime still needs:
 *   - GetAdaptersInfo / drive list fixes (fixes.inc)
 *   - dnsapi unixlib init skipped (its native part breaks the memory lock)
 *   - fake Xbox 360 pad through DirectInput (fakepad.inc)
 * Gone: fake CPU count, stand-in/retired/queued threads, wait slicing, park,
 * file/memory tracking, diagnostics. */
#include <windows.h>
#include <winternl.h>
#include <stdio.h>

static HANDLE logh = INVALID_HANDLE_VALUE;
static void lg(const char *fmt, ...)
{
    char buf[600]; va_list a; DWORD w;
    va_start(a, fmt); int n = _vsnprintf(buf, sizeof buf - 2, fmt, a); va_end(a);
    if (n < 0) n = sizeof buf - 2;
    buf[n++] = '\r'; buf[n++] = '\n';
    if (logh != INVALID_HANDLE_VALUE) WriteFile(logh, buf, n, &w, NULL);
}

typedef LONG NTSTATUS_;

static void *hook_stub(const char *name, void *fn)
{
    BYTE *s = (BYTE *)GetProcAddress(GetModuleHandleA("ntdll.dll"), name);
    if (!s || s[0] != 0xB8) { lg("hook %s: unexpected stub %p %02x", name, s, s ? s[0] : 0); return NULL; }
    BYTE *t = VirtualAlloc(NULL, 16, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    memcpy(t, s, 5); t[5] = 0xE9; *(DWORD *)(t + 6) = (DWORD)(s + 5) - (DWORD)(t + 10);
    DWORD old; VirtualProtect(s, 5, PAGE_EXECUTE_READWRITE, &old);
    s[0] = 0xE9; *(DWORD *)(s + 1) = (DWORD)fn - (DWORD)(s + 5);
    VirtualProtect(s, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), s, 5);
    lg("hook %s at %p ok", name, s);
    return t;
}

/* ---- dnsapi: refuse its unixlib init (NtQueryVirtualMemory classes 1000/1001) */
typedef NTSTATUS_ (WINAPI *pNtQVM)(HANDLE, PVOID, ULONG, PVOID, SIZE_T, PSIZE_T);
static pNtQVM tramp_qvm;
static const char *stristr_(const char *h, const char *n)
{
    for (; *h; h++) {
        const char *a = h, *b = n;
        while (*a && *b && ((*a | 32) == (*b | 32))) { a++; b++; }
        if (!*b) return h;
    }
    return NULL;
}
static NTSTATUS_ WINAPI hk_qvm(HANDLE p, PVOID addr, ULONG cls, PVOID buf, SIZE_T len, PSIZE_T ret)
{
    if ((cls == 1000 || cls == 1001) && len <= 16) {
        BYTE local[16] = {0}; char nm[MAX_PATH] = "?"; DWORD old = 0;
        GetModuleFileNameA((HMODULE)addr, nm, sizeof nm);
        if (stristr_(nm, "dnsapi.dll")) { lg("t=%lu unixlib init %s SKIPPED", GetTickCount(), nm); return (NTSTATUS_)0xC0000135; }
        NTSTATUS_ st = tramp_qvm(p, addr, cls, local, len, NULL);
        if (st >= 0 && buf) {
            BOOL chg = VirtualProtect(buf, len, PAGE_READWRITE, &old);
            memcpy(buf, local, len);
            if (chg) VirtualProtect(buf, len, old, &old);
        }
        if (ret) *ret = len;
        return st;
    }
    return tramp_qvm(p, addr, cls, buf, len, ret);
}

#include "fixes.inc"

typedef HRESULT (WINAPI *pDI8Create)(HINSTANCE, DWORD, REFIID, LPVOID *, LPUNKNOWN);
static pDI8Create real_create;
static void code_dumps(void) {}
#include "fakepad.inc"
#include "pool.inc"
#ifdef HITCH
#include "hitch.inc"
#endif
#include "unlock.inc"
#ifdef NEGCACHE
#include "negcache.inc"
#endif
#ifdef SETFIX
#include "setfix.inc"
#endif
#ifdef THREADS
#include "threads.inc"
#endif
#ifdef TRACE
#include "trace.inc"
#endif
HRESULT WINAPI DirectInput8Create(HINSTANCE hinst, DWORD ver, REFIID riid, LPVOID *out, LPUNKNOWN outer)
{
    if (!real_create) {
        char path[MAX_PATH]; HMODULE m;
        GetSystemDirectoryA(path, MAX_PATH); lstrcatA(path, "\\dinput8.dll");
        m = LoadLibraryA(path);
        real_create = m ? (pDI8Create)GetProcAddress(m, "DirectInput8Create") : NULL;
        if (!real_create || (void *)real_create == (void *)DirectInput8Create) { real_create = NULL; lg("real dinput8 not found"); return E_FAIL; }
    }
    HRESULT hr = real_create(hinst, ver, riid, out, outer);
    BOOL wide = IsEqualGUID(riid, &IID_IDirectInput8W);
    if (FAILED(hr) || !*out || (!wide && !IsEqualGUID(riid, &IID_IDirectInput8A))) return hr;
    Wrap *w = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*w));
    w->vtbl = di_vtbl; w->ref = 1; w->wide = wide; w->real = *out; *out = w;
    lg("t=%lu DirectInput8Create wrapped (fake Xbox 360 pad offered, wide=%d)", GetTickCount(), wide);
    return hr;
}

/* ---- online-login crash (~31 min in): nsOnlineConnection::StateLoggingInToRdv's
 * update (exe 0xabe070) reads this->+0x34 (the pending login request) without a
 * null check; offline there is no request -> read of address 0 at 0xabe09c.
 * Null now takes the function's own "not finished, retry next frame" exit
 * (0xabe1d6), the same as a request that is still pending. */
static void patch_rdv(void)
{
    static const BYTE want[12] = { 0x8b,0x46,0x34, 0x80,0x38,0x00, 0x0f,0x85,0x31,0x01,0x00,0x00 };
    BYTE *at = (BYTE *)0xabe099, *ret_wait = (BYTE *)0xabe1d6, *cont = (BYTE *)0xabe0a5;
    MEMORY_BASIC_INFORMATION mb;
    if (!VirtualQuery(at, &mb, sizeof mb) || mb.State != MEM_COMMIT || memcmp(at, want, sizeof want)) {
        lg("rdv patch: bytes differ, NOT applied"); return;
    }
    BYTE *s = VirtualAlloc(NULL, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE), *p = s;
    *p++ = 0x8b; *p++ = 0x46; *p++ = 0x34;                       /* mov eax,[esi+34] */
    *p++ = 0x85; *p++ = 0xc0;                                    /* test eax,eax */
    *p++ = 0x0f; *p++ = 0x84; *(DWORD *)p = (DWORD)(ret_wait - (p + 4)); p += 4;   /* jz wait */
    *p++ = 0x80; *p++ = 0x38; *p++ = 0x00;                       /* cmp byte [eax],0 */
    *p++ = 0x0f; *p++ = 0x85; *(DWORD *)p = (DWORD)(ret_wait - (p + 4)); p += 4;   /* jnz wait */
    *p++ = 0xe9; *(DWORD *)p = (DWORD)(cont - (p + 4)); p += 4;  /* jmp back */
    DWORD old; VirtualProtect(at, 12, PAGE_EXECUTE_READWRITE, &old);
    at[0] = 0xe9; *(DWORD *)(at + 1) = (DWORD)(s - (at + 5));
    memset(at + 5, 0x90, 7);
    VirtualProtect(at, 12, old, &old);
    FlushInstructionCache(GetCurrentProcess(), at, 12);
    lg("rdv patch: applied (null login request = still waiting)");
}

/* ---- Briggs "Square" crash: UI::Task::ConnectToServerTask::Start (exe 0x43f6c0)
 * takes the online connection (0xac47d0, null offline) and calls its
 * SetCallback (0xa13580) without a null check -> write to 0x14. The task's
 * own Update (0x43efe0) already copes with a null connection, so on null we
 * store it, mark the task done with result 1 (failed: +0x10 = 1, +0x18 = 1,
 * as OnResult 0x43f7f0 would) and leave through the function's epilogue. */
static void patch_connect_task(void)
{
    static const BYTE want[9] = { 0x8d,0x4d,0xf8, 0x51, 0x8b,0xc8, 0x89,0x46,0x04 };
    BYTE *at = (BYTE *)0x43f72a, *cont = (BYTE *)0x43f733, *leave = (BYTE *)0x43f753;
    MEMORY_BASIC_INFORMATION mb;
    if (!VirtualQuery(at, &mb, sizeof mb) || mb.State != MEM_COMMIT || memcmp(at, want, sizeof want)) {
        lg("connect patch: bytes differ, NOT applied"); return;
    }
    BYTE *s = VirtualAlloc(NULL, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE), *p = s;
    *p++ = 0x85; *p++ = 0xc0;                                    /* test eax,eax */
    *p++ = 0x74; *p++ = 14;                                      /* jz null (+14) */
    memcpy(p, want, 9); p += 9;                                  /* original 9 bytes */
    *p++ = 0xe9; *(DWORD *)p = (DWORD)(cont - (p + 4)); p += 4;  /* jmp 0x43f733 */
    /* null: */
    *p++ = 0x89; *p++ = 0x46; *p++ = 0x04;                       /* mov [esi+4],eax (0) */
    *p++ = 0xc7; *p++ = 0x46; *p++ = 0x10; *(DWORD *)p = 1; p += 4;  /* mov dword [esi+10],1 */
    *p++ = 0xc6; *p++ = 0x46; *p++ = 0x18; *p++ = 1;             /* mov byte [esi+18],1 */
    *p++ = 0xe9; *(DWORD *)p = (DWORD)(leave - (p + 4)); p += 4; /* jmp 0x43f753 */
    DWORD old; VirtualProtect(at, 9, PAGE_EXECUTE_READWRITE, &old);
    at[0] = 0xe9; *(DWORD *)(at + 1) = (DWORD)(s - (at + 5));
    memset(at + 5, 0x90, 4);
    VirtualProtect(at, 9, old, &old);
    FlushInstructionCache(GetCurrentProcess(), at, 9);
    lg("connect patch: applied (no connection = connect task fails cleanly)");
}

/* ---- saves: the exe's savegame library (0x1f66xxx, next to "UNDEFINED_SAVEGAMEPATH")
 * picks its backend with 0x1f66192: mode 1 = Ubisoft launcher cloud storage, mode 2
 * = local files in Documents\Ubisoft\Blacklist\Save\SAMFISHER. Without the real
 * launcher the cloud backend saves nothing (every start = new game), so answer
 * "not cloud": `sete al` -> `xor al,al; nop`. A copy that already has these bytes
 * (or another build) is left alone. */
static void patch_local_saves(void)
{
    static const BYTE want[3] = { 0x0f, 0x94, 0xc0 }, local[3] = { 0x30, 0xc0, 0x90 };
    BYTE *at = (BYTE *)0x1f661ae;
    MEMORY_BASIC_INFORMATION mb;
    if (!VirtualQuery(at, &mb, sizeof mb) || mb.State != MEM_COMMIT) { lg("local saves: no code at %p", at); return; }
    if (!memcmp(at, local, 3)) { lg("local saves: exe already uses local saves"); return; }
    if (memcmp(at - 7, "\x83\x3d\x50\x97\x3c\x03\x01", 7) || memcmp(at, want, 3)) { lg("local saves: bytes differ, NOT applied"); return; }
    DWORD old; VirtualProtect(at, 3, PAGE_EXECUTE_READWRITE, &old);
    memcpy(at, local, 3);
    VirtualProtect(at, 3, old, &old);
    FlushInstructionCache(GetCurrentProcess(), at, 3);
    lg("local saves: applied (savegames in Documents\\Ubisoft\\Blacklist\\Save)");
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID r)
{
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(h);
        logh = CreateFileA("dinput8_proxy.log", GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
        lg("blslim10: start t=%lu (gear unlock v2; hitch logger only with -DHITCH)", GetTickCount());
        tramp_qvm = hook_stub("NtQueryVirtualMemory", hk_qvm);
        install_fixes();
        patch_pool();
        patch_rdv();
        patch_connect_task();
        patch_unlock();
        patch_local_saves();
#ifdef HITCH
        hitch_install();
#endif
#ifdef NEGCACHE
        negcache_install();
#endif
#ifdef THREADS
        threads_install();
#endif
#ifdef TRACE
        trace_install();
#endif
#ifdef SETFIX
        setfix_install();   /* last: must see the exe's own return address */
#endif
    }
    return TRUE;
}
