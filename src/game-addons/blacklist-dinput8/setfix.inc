/* ---- setfix (-DSETFIX): coalesce the streaming ring's "space freed" SetEvent.
 * The exe's ring-buffer reader (0x795060) calls SetEvent(ring+0x290) after
 * every read while less than 256 KB is free (sites 0x7950d9 / 0x795181).
 * Deserialisation does many tiny reads, so in heavy spots the main thread
 * makes 20-35k SetEvent calls per second. On Windows that is ~1 us each; under
 * Wine each is a wineserver round trip (~45 us on the PS4) -> the 0.5-1.8 s
 * freezes (s5: 31446 calls = 1433 ms of a 1615 ms freeze).
 * Fix: for those two call sites only, do at most one real SetEvent per handle
 * per SF_WINDOW us; a set asked for inside the window is remembered and a
 * small flusher thread issues it within ~SF_WINDOW + 2 ms. Every requested set
 * still happens (just merged and at most a few ms late), so the producer can
 * never miss a wake-up. -DSETFIX_ANY applies it to every caller (test only). */
#define SF_WINDOW 1000   /* us */
#define SF_SLOTS 8
static BOOL (WINAPI *sf_real)(HANDLE);
static struct { volatile HANDLE h; volatile LONG pending; volatile LONGLONG last; } sf_slot[SF_SLOTS];
static volatile LONG sf_n_real, sf_n_merged, sf_n_flush;
static LARGE_INTEGER sf_qf; static DWORD_PTR sf_base;
/* flusher sleeps on sf_wake when nothing was merged for SF_IDLE us */
#define SF_IDLE 50000
static HANDLE sf_wake; static volatile LONG sf_idle; static volatile LONGLONG sf_last_merge;

static LONGLONG sf_now(void) { LARGE_INTEGER c; QueryPerformanceCounter(&c); return c.QuadPart / sf_qf.QuadPart * 1000000 + c.QuadPart % sf_qf.QuadPart * 1000000 / sf_qf.QuadPart; }
static int sf_site(void *ret)
{
#ifdef SETFIX_ANY   /* test: any caller inside the exe image (still catches a wrapper hiding the exe's address) */
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(sf_base + ((IMAGE_DOS_HEADER *)sf_base)->e_lfanew);
    return (DWORD_PTR)ret - sf_base < nt->OptionalHeader.SizeOfImage;
#else
    DWORD_PTR rva = (DWORD_PTR)ret - sf_base;
    return rva == 0x7950df - 0x400000 || rva == 0x795187 - 0x400000;
#endif
}
static int sf_find(HANDLE h)
{
    for (int i = 0; i < SF_SLOTS; i++) if (sf_slot[i].h == h) return i;
    for (int i = 0; i < SF_SLOTS; i++)
        if (!sf_slot[i].h && InterlockedCompareExchangePointer((PVOID *)&sf_slot[i].h, h, NULL) == NULL) return i;
    for (int i = 0; i < SF_SLOTS; i++) if (sf_slot[i].h == h) return i;   /* lost a race to the same handle */
    return -1;
}
static BOOL WINAPI sf_set(HANDLE h)
{
    int i;
    if (!sf_site(__builtin_return_address(0)) || (i = sf_find(h)) < 0) return sf_real(h);
    LONGLONG now = sf_now();
    if (now - sf_slot[i].last < SF_WINDOW) {
        InterlockedExchange(&sf_slot[i].pending, 1); InterlockedIncrement(&sf_n_merged); sf_last_merge = now;
        if (sf_idle && InterlockedExchange(&sf_idle, 0)) sf_real(sf_wake);
        return TRUE;
    }
    InterlockedExchange(&sf_slot[i].pending, 0);
    sf_slot[i].last = now; InterlockedIncrement(&sf_n_real);
    return sf_real(h);
}
/* the handle may be closed by the game (ring destroyed): forget it, flushing first */
static BOOL (WINAPI *sf_realclose)(HANDLE);
static BOOL WINAPI sf_close(HANDLE h)
{
    for (int i = 0; i < SF_SLOTS; i++) if (sf_slot[i].h == h) {
        if (InterlockedExchange(&sf_slot[i].pending, 0)) sf_real(h);
        sf_slot[i].last = 0; sf_slot[i].h = NULL;
    }
    return sf_realclose(h);
}
static DWORD WINAPI sf_flusher(LPVOID p)
{
    (void)p; LONGLONG rep = sf_now();
    for (;;) {
        Sleep(1);
        LONGLONG now = sf_now();
        if (now - sf_last_merge > SF_IDLE) {
            int any = 0;
            for (int i = 0; i < SF_SLOTS; i++) if (sf_slot[i].h && sf_slot[i].pending) any = 1;
            if (!any) {
                InterlockedExchange(&sf_idle, 1);
                /* re-check after publishing idle: a merge that raced us either saw idle=1 (and will wake us) or is visible now */
                for (int i = 0; i < SF_SLOTS; i++) if (sf_slot[i].h && sf_slot[i].pending) any = 1;
                if (any) InterlockedExchange(&sf_idle, 0);
                else WaitForSingleObject(sf_wake, 1000);
                InterlockedExchange(&sf_idle, 0);
                now = sf_now();
            }
        }
        for (int i = 0; i < SF_SLOTS; i++) {
            HANDLE h = sf_slot[i].h;
            if (!h || !sf_slot[i].pending || now - sf_slot[i].last < SF_WINDOW) continue;
            if (InterlockedExchange(&sf_slot[i].pending, 0)) { sf_slot[i].last = now; sf_real(h); InterlockedIncrement(&sf_n_flush); }
        }
        if (now - rep >= 60000000) {
            rep = now;
            lg("setfix: last minute real %ld merged %ld flushed %ld", InterlockedExchange(&sf_n_real, 0), InterlockedExchange(&sf_n_merged, 0), InterlockedExchange(&sf_n_flush, 0));
        }
    }
    return 0;
}
static int sf_iat(const char *dll, const char *fn, void *hook, void **orig)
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
/* poll loops that only re-check a memory flag: shorter sleep = notice sooner.
 * 0xd1d270: main queues a marker to the async loader and polls it with Sleep(100)
 *           (loading screens / cutscene skips) -> Sleep(2)
 * 0x216d508: wait for a just-created thread to report it started, Sleep(10) -> Sleep(1) */
static int sf_patch_sleep(DWORD va, BYTE from, BYTE to)
{
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(sf_base + ((IMAGE_DOS_HEADER *)sf_base)->e_lfanew);
    if (va - 0x400000 + 4 > nt->OptionalHeader.SizeOfImage) return 0;
    BYTE *p = (BYTE *)(sf_base + va - 0x400000);
    if (p[0] != 0x6a || p[1] != from || p[2] != 0xff || p[3] != 0xd7) return 0;
    DWORD old; VirtualProtect(p + 1, 1, PAGE_EXECUTE_READWRITE, &old); p[1] = to; VirtualProtect(p + 1, 1, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, 4);
    return 1;
}
static void setfix_install(void)
{
    QueryPerformanceFrequency(&sf_qf); sf_base = (DWORD_PTR)GetModuleHandleA(NULL);
    int ok = sf_iat("KERNEL32.dll", "SetEvent", sf_set, (void **)&sf_real);
    ok += sf_iat("KERNEL32.dll", "CloseHandle", sf_close, (void **)&sf_realclose);
    sf_wake = CreateEventA(NULL, FALSE, FALSE, NULL);
    if (sf_real) CreateThread(NULL, 0, sf_flusher, NULL, 0, NULL);
    int pl = sf_patch_sleep(0xd1d270, 0x64, 2);
    int pt = sf_patch_sleep(0x216d508, 0x0a, 1);
    lg("setfix: loader poll Sleep(100)->2 %s, thread-start poll Sleep(10)->1 %s", pl ? "patched" : "NOT FOUND", pt ? "patched" : "NOT FOUND");
    lg("setfix: %d of 2 imports hooked, ring SetEvent merged to 1 per %d us%s", ok, SF_WINDOW,
#ifdef SETFIX_ANY
       " (ANY caller: test build)"
#else
       ""
#endif
    );
}
