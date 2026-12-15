/* ---- threads: log the exe's thread priority / affinity / creation calls,
 * and with -DTHREADFIX keep every game thread at normal priority, unpinned.
 * Why: with pw_sched, Wine maps a raised Windows priority to a higher native
 * SCHED_RR priority (server/thread.c ps5_native_priority), and on the PS4 a
 * busy higher-priority thread never lets a lower one run on that CPU. A
 * raised thread that spins can then starve the game thread (Blacklist's
 * ~1.4 s freezes: CPU busy, game thread silent). */
typedef BOOL (WINAPI *thSTP)(HANDLE, int);
typedef DWORD_PTR (WINAPI *thSTAM)(HANDLE, DWORD_PTR);
typedef DWORD (WINAPI *thSTIP)(HANDLE, DWORD);
typedef BOOL (WINAPI *thSTPB)(HANDLE, BOOL);
typedef HANDLE (WINAPI *thCT)(LPSECURITY_ATTRIBUTES, SIZE_T, LPTHREAD_START_ROUTINE, LPVOID, DWORD, LPDWORD);
static thSTP t_stp; static thSTAM t_stam; static thSTIP t_stip; static thSTPB t_stpb; static thCT t_ct;
static volatile LONG th_calls;
#define TH_LOG_MAX 400

static DWORD th_tid(HANDLE h)
{
    typedef DWORD (WINAPI *pGTI)(HANDLE); static pGTI gti;
    if (!gti) gti = (pGTI)GetProcAddress(GetModuleHandleA("kernel32.dll"), "GetThreadId");
    return gti ? gti(h) : 0;
}
static BOOL WINAPI th_stp(HANDLE h, int p)
{
    int use = p;
#ifdef THREADFIX
    if (p > THREAD_PRIORITY_NORMAL) use = THREAD_PRIORITY_NORMAL;
#endif
    BOOL r = t_stp(h, use);
    if (InterlockedIncrement(&th_calls) <= TH_LOG_MAX)
        lg("threads: SetThreadPriority tid %04lx %d%s -> %d (caller %p)", th_tid(h), p, use != p ? " (kept normal)" : "", r, __builtin_return_address(0));
    return r;
}
static DWORD_PTR WINAPI th_stam(HANDLE h, DWORD_PTR m)
{
#ifdef THREADFIX
    DWORD_PTR r = 0xff;   /* "previous mask": every CPU; the call itself is skipped */
#else
    DWORD_PTR r = t_stam(h, m);
#endif
    if (InterlockedIncrement(&th_calls) <= TH_LOG_MAX)
        lg("threads: SetThreadAffinityMask tid %04lx mask %lx%s -> %lx (caller %p)", th_tid(h), (DWORD)m,
#ifdef THREADFIX
           " (skipped)",
#else
           "",
#endif
           (DWORD)r, __builtin_return_address(0));
    return r;
}
static DWORD WINAPI th_stip(HANDLE h, DWORD i)
{
#ifdef THREADFIX
    DWORD r = 0;
#else
    DWORD r = t_stip(h, i);
#endif
    if (InterlockedIncrement(&th_calls) <= TH_LOG_MAX)
        lg("threads: SetThreadIdealProcessor tid %04lx cpu %lu -> %lu (caller %p)", th_tid(h), i, r, __builtin_return_address(0));
    return r;
}
static BOOL WINAPI th_stpb(HANDLE h, BOOL d)
{
    BOOL r = t_stpb(h, d);
    if (InterlockedIncrement(&th_calls) <= TH_LOG_MAX)
        lg("threads: SetThreadPriorityBoost tid %04lx disable %d -> %d", th_tid(h), d, r);
    return r;
}
/* thread start latency: time from CreateThread to the new thread's first
 * instruction (not for CREATE_SUSPENDED), plus how long CreateThread itself took */
typedef struct { LPTHREAD_START_ROUTINE fn; LPVOID arg; LONGLONG t0; } th_tramp_t;
static LONGLONG th_us(void) { LARGE_INTEGER c, f; QueryPerformanceCounter(&c); QueryPerformanceFrequency(&f); return c.QuadPart / f.QuadPart * 1000000 + c.QuadPart % f.QuadPart * 1000000 / f.QuadPart; }
static volatile LONG th_slow_n;
static DWORD WINAPI th_tramp(LPVOID p)
{
    th_tramp_t t = *(th_tramp_t *)p; HeapFree(GetProcessHeap(), 0, p);
    LONGLONG d = th_us() - t.t0;
    if (d >= 20000 && InterlockedIncrement(&th_slow_n) <= 300)
        lg("threads: tid %04lx (start %p) began running %.1f ms after CreateThread", GetCurrentThreadId(), t.fn, d / 1e3);
    return t.fn(t.arg);
}
#ifdef THREADPOOL
/* spare threads: on the PS4 a new Wine thread needs 45-700 ms before its first
 * instruction, and the game often waits for a new thread to start (0x216d508
 * poll: 0.75 s freezes). Keep a few threads already started and parked; a
 * plain CreateThread (no flags / security attrs, stack within the exe default)
 * hands its routine to a spare and returns the spare's own handle and id. The
 * spare runs fn(arg) and exits with its return value, so waits on the handle,
 * GetExitCodeThread and CloseHandle behave as for a fresh thread. Spares are
 * refilled in the background. */
#define SP_N 8
typedef struct { HANDLE h, go, ready; DWORD tid; LONG gen; LPTHREAD_START_ROUTINE fn; LPVOID arg; LONGLONG t0; } spare_t;
static spare_t *volatile sp_slot[SP_N];
static HANDLE sp_refill; static SIZE_T sp_reserve; static volatile LONG sp_taken, sp_fallback, sp_retired;
/* DLL generation: a spare made before some DLL was loaded never got that DLL's
 * per-thread setup (DLL_THREAD_ATTACH / TLS); on exit it would still run that
 * DLL's thread-detach under the loader lock. s7/s8: whole process locked while
 * loading a level with the pool on. Every DLL load makes all existing spares
 * stale; stale spares are retired, never handed out. */
static volatile LONG sp_gen;
static VOID CALLBACK sp_dllnote(ULONG reason, const void *data, PVOID ctx)
{
    (void)data; (void)ctx;
    if (reason == 1) { InterlockedIncrement(&sp_gen); if (sp_refill) SetEvent(sp_refill); }
}
static DWORD WINAPI sp_main(LPVOID p)
{
    spare_t *s = p;
    SetEvent(s->ready);
    WaitForSingleObject(s->go, INFINITE);
    CloseHandle(s->go);
    if (!s->fn) { HeapFree(GetProcessHeap(), 0, s); return 0; }   /* retired */
    LPTHREAD_START_ROUTINE fn = s->fn; LPVOID arg = s->arg; LONGLONG d = th_us() - s->t0;
    HeapFree(GetProcessHeap(), 0, s);
    if (d >= 5000) lg("threads: spare tid %04lx (start %p) began running %.1f ms after CreateThread", GetCurrentThreadId(), fn, d / 1e3);
    return fn(arg);
}
static DWORD WINAPI sp_filler(LPVOID p)
{
    (void)p;
    for (;;) {
        for (int i = 0; i < SP_N; i++) {
            spare_t *old = sp_slot[i];
            if (old && old->gen != sp_gen && InterlockedCompareExchangePointer((PVOID *)&sp_slot[i], NULL, old) == old) {
                HANDLE h = old->h; old->fn = NULL; SetEvent(old->go); CloseHandle(h);
                if (InterlockedIncrement(&sp_retired) <= 50) lg("threads: stale spare retired by refiller (gen %ld -> %ld)", old->gen, sp_gen);
            }
            if (sp_slot[i]) continue;
            spare_t *s = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof *s);
            if (!s) break;
            s->go = CreateEventA(NULL, FALSE, FALSE, NULL); s->ready = CreateEventA(NULL, FALSE, FALSE, NULL);
            if (!s->go || !s->ready) { if (s->go) CloseHandle(s->go); if (s->ready) CloseHandle(s->ready); HeapFree(GetProcessHeap(), 0, s); break; }
            HANDLE rd = s->ready;
            s->gen = sp_gen;
            s->h = t_ct(NULL, 0, sp_main, s, 0, &s->tid);
            if (!s->h) { CloseHandle(s->go); CloseHandle(rd); HeapFree(GetProcessHeap(), 0, s); break; }
            /* publish only once it is really running and parked: a hand-off never pays the start latency */
            WaitForSingleObject(rd, INFINITE); CloseHandle(rd);
            sp_slot[i] = s;
        }
        WaitForSingleObject(sp_refill, INFINITE);
    }
    return 0;
}
static HANDLE sp_take(LPSECURITY_ATTRIBUTES sa, SIZE_T st, LPTHREAD_START_ROUTINE fn, LPVOID arg, DWORD fl, LPDWORD id)
{
    /* only the C runtime's _beginthreadex threads (start 0x24a7d9c): the CRT fills
     * in everything before CreateThread. Not the engine workers (0x7be750): they
     * spin Sleep(0) until their creator stores the handle after CreateThread
     * returns; an instantly started spare spins against its creator (s7: whole
     * process locked up while loading a level). */
#ifndef THREADPOOL_ANY
    if ((DWORD_PTR)fn - (DWORD_PTR)GetModuleHandleA(NULL) != 0x24a7d9c - 0x400000) return NULL;
#endif
    if (sa || fl || st > sp_reserve) { InterlockedIncrement(&sp_fallback); return NULL; }
    for (int i = 0; i < SP_N; i++) {
        spare_t *s = InterlockedExchangePointer((PVOID *)&sp_slot[i], NULL);
        if (!s) continue;
        if (s->gen != sp_gen) {   /* stale: retire it, try the next */
            HANDLE oh = s->h; s->fn = NULL; SetEvent(s->go); CloseHandle(oh);
            if (InterlockedIncrement(&sp_retired) <= 50) lg("threads: stale spare retired at CreateThread (DLL loaded since it was made)");
            continue;
        }
        s->fn = fn; s->arg = arg; s->t0 = th_us();
        HANDLE h = s->h; DWORD tid = s->tid;
        SetEvent(sp_refill);
        SetEvent(s->go);           /* s is freed by the spare from here on */
        if (id) *id = tid;
        InterlockedIncrement(&sp_taken);
        return h;
    }
    InterlockedIncrement(&sp_fallback);
    SetEvent(sp_refill);
    return NULL;
}
static void sp_install(void)
{
    BYTE *base = (BYTE *)GetModuleHandleA(NULL);
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    sp_reserve = nt->OptionalHeader.SizeOfStackReserve;
    typedef LONG (NTAPI *pLRDN)(ULONG, PVOID, PVOID, PVOID *);
    pLRDN reg = (pLRDN)GetProcAddress(GetModuleHandleA("ntdll.dll"), "LdrRegisterDllNotification");
    static PVOID cookie;
    if (!reg || reg(0, (PVOID)sp_dllnote, NULL, &cookie) != 0) { lg("threads: spare-thread pool OFF (no DLL load notification)"); return; }
    sp_refill = CreateEventA(NULL, FALSE, FALSE, NULL);
    t_ct(NULL, 0, sp_filler, NULL, 0, NULL);
    lg("threads: spare-thread pool ON for CRT threads only (%d spares, stack reserve %lu KB)", SP_N, (DWORD)(sp_reserve >> 10));
}
#endif
static HANDLE WINAPI th_ct(LPSECURITY_ATTRIBUTES sa, SIZE_T st, LPTHREAD_START_ROUTINE fn, LPVOID arg, DWORD fl, LPDWORD id)
{
    DWORD tid = 0; LONGLONG t0 = th_us(); HANDLE r;
#ifdef THREADPOOL
    if (t_ct && (r = sp_take(sa, st, fn, arg, fl, &tid))) {
        if (id) *id = tid;
        if (InterlockedIncrement(&th_calls) <= TH_LOG_MAX)
            lg("threads: CreateThread tid %04lx start %p flags %lx (caller %p) -> spare", tid, fn, fl, __builtin_return_address(0));
        return r;
    }
#endif
    th_tramp_t *t = (fl & CREATE_SUSPENDED) ? NULL : HeapAlloc(GetProcessHeap(), 0, sizeof *t);
    if (t) { t->fn = fn; t->arg = arg; t->t0 = t0; r = t_ct(sa, st, th_tramp, t, fl, &tid); if (!r) HeapFree(GetProcessHeap(), 0, t); }
    else r = t_ct(sa, st, fn, arg, fl, &tid);
    LONGLONG d = th_us() - t0;
    if (id) *id = tid;
    if (InterlockedIncrement(&th_calls) <= TH_LOG_MAX || d >= 20000)
        lg("threads: CreateThread tid %04lx start %p flags %lx (caller %p) call %.1f ms", tid, fn, fl, __builtin_return_address(0), d / 1e3);
    return r;
}
static int th_iat(const char *dll, const char *fn, void *hook, void **orig)
{
    BYTE *base = (BYTE *)GetModuleHandleA(NULL);
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    IMAGE_DATA_DIRECTORY *dir = &nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    for (IMAGE_IMPORT_DESCRIPTOR *imp = (void *)(base + dir->VirtualAddress); imp->Name; imp++) {
        if (_stricmp((char *)(base + imp->Name), dll)) continue;
        IMAGE_THUNK_DATA *names = (void *)(base + (imp->OriginalFirstThunk ? imp->OriginalFirstThunk : imp->FirstThunk));
        IMAGE_THUNK_DATA *iat = (void *)(base + imp->FirstThunk);
        for (; names->u1.AddressOfData; names++, iat++) {
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal)) continue;
            if (strcmp((char *)((IMAGE_IMPORT_BY_NAME *)(base + names->u1.AddressOfData))->Name, fn)) continue;
            DWORD old; VirtualProtect(&iat->u1.Function, 4, PAGE_READWRITE, &old);
            *orig = (void *)iat->u1.Function; iat->u1.Function = (ULONG_PTR)hook;
            VirtualProtect(&iat->u1.Function, 4, old, &old);
            return 1;
        }
    }
    return 0;
}
static void threads_install(void)
{
    int ok = 0;
    ok += th_iat("KERNEL32.dll", "SetThreadPriority", th_stp, (void **)&t_stp);
    ok += th_iat("KERNEL32.dll", "SetThreadAffinityMask", th_stam, (void **)&t_stam);
    ok += th_iat("KERNEL32.dll", "SetThreadIdealProcessor", th_stip, (void **)&t_stip);
    ok += th_iat("KERNEL32.dll", "SetThreadPriorityBoost", th_stpb, (void **)&t_stpb);
    ok += th_iat("KERNEL32.dll", "CreateThread", th_ct, (void **)&t_ct);
#ifdef THREADPOOL
    if (t_ct) sp_install();
#endif
    lg("threads: %d of 5 imports hooked, %s", ok,
#ifdef THREADFIX
       "FIX ON: raised priorities kept normal, affinity/ideal-CPU calls skipped"
#else
       "log only"
#endif
    );
}
