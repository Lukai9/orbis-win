/* ---- hitch logger: for every frame over HITCH_MS, what the game thread and
 * the render (Present) thread were executing while the screen stood still.
 * Present is hooked through the exe's import of d3d9!Direct3DCreate9 ->
 * IDirect3D9::CreateDevice (slot 16) -> IDirect3DDevice9::Present (slot 17).
 * A monitor thread checks every 5 ms; once no Present came for HITCH_MS it
 * samples both threads (EIP + 2 frame-pointer callers) until the next
 * Present, then logs the duration and the most frequent call sites. Once a
 * minute: frames, average fps, hitches. */
#include <d3d9.h>
#define HITCH_MS 100
static LARGE_INTEGER h_qf;
static volatile LONGLONG h_last_us;        /* time of the last Present */
static volatile LONG h_frames;
static volatile DWORD h_render_tid;
static DWORD h_main_tid;
static LONGLONG h_now(void) { LARGE_INTEGER a; QueryPerformanceCounter(&a); return a.QuadPart * 1000000 / h_qf.QuadPart; }

typedef HRESULT (WINAPI *pPresent)(IDirect3DDevice9 *, const RECT *, const RECT *, HWND, const RGNDATA *);
typedef HRESULT (WINAPI *pCreateDevice)(IDirect3D9 *, UINT, D3DDEVTYPE, HWND, DWORD, D3DPRESENT_PARAMETERS *, IDirect3DDevice9 **);
typedef IDirect3D9 *(WINAPI *pD3DCreate9)(UINT);
static pPresent o_present; static pCreateDevice o_createdevice; static pD3DCreate9 o_create9;

static HRESULT WINAPI h_present(IDirect3DDevice9 *d, const RECT *a, const RECT *b, HWND w, const RGNDATA *r)
{
    HRESULT hr = o_present(d, a, b, w, r);
    h_render_tid = GetCurrentThreadId();
    h_last_us = h_now();
    InterlockedIncrement(&h_frames);
    return hr;
}
static void h_patch_slot(void **vt, int slot, void *fn, void **orig)
{
    if (vt[slot] == fn) return;
    DWORD old; VirtualProtect(&vt[slot], sizeof(void *), PAGE_EXECUTE_READWRITE, &old);
    *orig = vt[slot]; vt[slot] = fn;
    VirtualProtect(&vt[slot], sizeof(void *), old, &old);
}
static HRESULT WINAPI h_createdevice(IDirect3D9 *self, UINT ad, D3DDEVTYPE t, HWND w, DWORD f, D3DPRESENT_PARAMETERS *pp, IDirect3DDevice9 **out)
{
    HRESULT hr = o_createdevice(self, ad, t, w, f, pp, out);
    if (SUCCEEDED(hr) && out && *out) {
        h_patch_slot(*(void ***)*out, 17, (void *)h_present, (void **)&o_present);
        lg("hitch: Present hooked (device %p)", *out);
    }
    return hr;
}
static IDirect3D9 *WINAPI h_create9(UINT v)
{
    IDirect3D9 *d = o_create9(v);
    if (d) h_patch_slot(*(void ***)d, 16, (void *)h_createdevice, (void **)&o_createdevice);
    return d;
}

/* call-site table for one hitch, per thread */
#define HS 256
typedef struct { DWORD eip, c1, c2; LONG n; } HSite;
typedef struct { HSite s[HS]; LONG total; } HTab;
static HTab h_tab[3];                      /* 0 = game (main) thread, 1 = render thread, 2 = game thread, continuous 10 s window */
static void h_add(HTab *t, DWORD eip, DWORD c1, DWORD c2)
{
    t->total++;
    for (int i = 0; i < HS; i++) {
        HSite *e = &t->s[i];
        if (e->n && e->eip == eip && e->c1 == c1 && e->c2 == c2) { e->n++; return; }
        if (!e->n) { e->eip = eip; e->c1 = c1; e->c2 = c2; e->n = 1; return; }
    }
}
static void h_sample(HANDLE th, HTab *t)
{
    if (!th || SuspendThread(th) == (DWORD)-1) return;
    CONTEXT c; c.ContextFlags = CONTEXT_CONTROL;
    DWORD eip = 0, r1 = 0, r2 = 0;
    if (GetThreadContext(th, &c)) {
        DWORD ebp = c.Ebp, esp = c.Esp; eip = c.Eip;
        /* ReadProcessMemory instead of a plain read: a bad frame pointer
         * fails the call instead of faulting this thread */
        DWORD f[2];
        if (ebp >= esp && ebp < esp + 0x100000 && !(ebp & 3) &&
            ReadProcessMemory(GetCurrentProcess(), (void *)(ULONG_PTR)ebp, f, 8, NULL)) {
            r1 = f[1]; DWORD e2 = f[0];
            if (e2 > ebp && e2 < esp + 0x100000 && !(e2 & 3) &&
                ReadProcessMemory(GetCurrentProcess(), (void *)(ULONG_PTR)e2, f, 8, NULL)) r2 = f[1];
        }
    }
    ResumeThread(th);
    if (eip) h_add(t, eip, r1, r2);
}
static const char *h_where(DWORD a, char *buf, int n)
{
    HMODULE m = NULL; char p[MAX_PATH];
    if (!a) { snprintf(buf, n, "-"); return buf; }
    if (GetModuleHandleExA(6, (LPCSTR)(ULONG_PTR)a, &m) && m && GetModuleFileNameA(m, p, sizeof p)) {
        const char *b = strrchr(p, '\\'); b = b ? b + 1 : p;
        if (m == GetModuleHandleA(NULL)) snprintf(buf, n, "exe:%08lx", a);
        else snprintf(buf, n, "%s+%lx", b, a - (DWORD)(ULONG_PTR)m);
    } else snprintf(buf, n, "?%08lx", a);
    return buf;
}
static void h_dump(int k, const char *name)
{
    HTab *t = &h_tab[k];
    if (!t->total) { lg("    %s: no samples", name); return; }
    for (int top = 0; top < (k == 2 ? 5 : 4); top++) {
        int b = -1;
        for (int i = 0; i < HS; i++) if (t->s[i].n && (b < 0 || t->s[i].n > t->s[b].n)) b = i;
        if (b < 0) break;
        char w0[96], w1[96], w2[96];
        lg("    %s %3ld%%  %s <- %s <- %s", name, 100 * t->s[b].n / t->total,
           h_where(t->s[b].eip, w0, sizeof w0), h_where(t->s[b].c1, w1, sizeof w1), h_where(t->s[b].c2, w2, sizeof w2));
        t->s[b].n = 0;
    }
    memset(t, 0, sizeof *t);
}

/* ---- per 10 s window: which threads used CPU (GetThreadTimes) */
#include <tlhelp32.h>
typedef LONG (WINAPI *pNtQIT)(HANDLE, int, void *, ULONG, ULONG *);
#define TC 192
typedef struct { DWORD tid; ULONGLONG t; } TCpu;
static TCpu h_cpu[TC];
static void h_cpu_window(double secs)
{
    static pNtQIT qit; if (!qit) qit = (pNtQIT)GetProcAddress(GetModuleHandleA("ntdll.dll"), "NtQueryInformationThread");
    HANDLE sn = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (sn == INVALID_HANDLE_VALUE) return;
    struct { DWORD tid; DWORD start; LONG ms; } top[6]; int nt = 0, nthreads = 0; LONG total = 0;
    THREADENTRY32 te; te.dwSize = sizeof te;
    for (BOOL ok = Thread32First(sn, &te); ok; ok = Thread32Next(sn, &te)) {
        if (te.th32OwnerProcessID != GetCurrentProcessId()) continue;
        nthreads++;
        HANDLE th = OpenThread(THREAD_QUERY_INFORMATION, FALSE, te.th32ThreadID);
        if (!th) continue;
        FILETIME c, e, k, u; ULONGLONG t = 0; DWORD start = 0;
        if (GetThreadTimes(th, &c, &e, &k, &u))
            t = (((ULONGLONG)k.dwHighDateTime << 32) | k.dwLowDateTime) + (((ULONGLONG)u.dwHighDateTime << 32) | u.dwLowDateTime);
        if (qit) qit(th, 9, &start, sizeof start, NULL);
        CloseHandle(th);
        int i; for (i = 0; i < TC && h_cpu[i].tid && h_cpu[i].tid != te.th32ThreadID; i++) ;
        if (i == TC) continue;
        LONG ms = h_cpu[i].tid ? (LONG)((t - h_cpu[i].t) / 10000) : 0;
        h_cpu[i].tid = te.th32ThreadID; h_cpu[i].t = t;
        if (ms <= 0) continue;
        total += ms;
        int j = nt < 6 ? nt++ : 5;
        if (nt == 6 && j == 5 && ms <= top[5].ms) continue;
        top[j].tid = te.th32ThreadID; top[j].start = start; top[j].ms = ms;
        for (; j > 0 && top[j].ms > top[j - 1].ms; j--) { typeof(top[0]) x = top[j]; top[j] = top[j - 1]; top[j - 1] = x; }
    }
    CloseHandle(sn);
    char b[200]; int o = snprintf(b, sizeof b, "    cpu: %d threads, %.0f%% of one core total |", nthreads, total / (secs * 10));
    for (int j = 0; j < nt && j < 5 && o < (int)sizeof b - 40; j++) {
        char w[64]; o += snprintf(b + o, sizeof b - o, " %04lx %s %.0f%%", top[j].tid, h_where(top[j].start, w, sizeof w), top[j].ms / (secs * 10));
    }
    lg("%s", b);
}
static DWORD WINAPI h_monitor(void *p)
{
    HANDLE thm = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, h_main_tid), thr = NULL;
    DWORD thr_id = 0;
    /* blslim7: normal priority, no thread sampling (SuspendThread costs the
     * wineserver 50+ ms per call on the PS4 and stalls every thread) */
    LONGLONG minute_start = h_now(), hitch_ms_sum = 0; LONG minute_frames0 = 0, hitches = 0, hitch_no = 0;
    LONGLONG in_hitch_since = 0;            /* h_last_us value the hitch started from */
    LONGLONG win_start = h_now(); LONG win_frames0 = 0, tick = 0;
    for (;;) {
        Sleep(5);
        LONGLONG now = h_now(), last = h_last_us;
        if (!last) continue;                /* no frame yet */
        if (h_render_tid != thr_id) {
            if (thr) CloseHandle(thr);
            thr_id = h_render_tid;
            thr = thr_id == h_main_tid ? NULL : OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, thr_id);
        }
        if (in_hitch_since && last != in_hitch_since) {   /* hitch over */
            LONG ms = (LONG)((last - in_hitch_since) / 1000);
            hitches++; hitch_no++; hitch_ms_sum += ms;
            lg("hitch #%ld: %ld ms at t=%.1fs (render thread %s)", hitch_no, ms, (in_hitch_since / 1000) / 1000.0,
               thr ? "separate" : "= game thread");
            in_hitch_since = 0;
        } else if (!in_hitch_since && now - last > HITCH_MS * 1000) {
            in_hitch_since = last;
            memset(h_tab, 0, sizeof h_tab);
        }
        (void)thm;
        if (now - win_start >= 10000000) {
            LONG f = h_frames; double secs = (now - win_start) / 1e6;
            lg("window t=%.0fs: %.1f fps", now / 1e6, (f - win_frames0) / secs);
            win_start = now; win_frames0 = f;
        }
        if (now - minute_start >= 60000000) {
            LONG f = h_frames;
            lg("minute: %.1f fps avg, %ld hitches (%lld ms frozen)", (f - minute_frames0) * 1e6 / (now - minute_start), hitches, hitch_ms_sum);
            minute_start = now; minute_frames0 = f; hitches = 0; hitch_ms_sum = 0;
        }
    }
}
static void hitch_install(void)
{
    QueryPerformanceFrequency(&h_qf);
    h_main_tid = GetCurrentThreadId();
    BYTE *base = (BYTE *)GetModuleHandleA(NULL);
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    IMAGE_DATA_DIRECTORY *dir = &nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    for (IMAGE_IMPORT_DESCRIPTOR *imp = (void *)(base + dir->VirtualAddress); imp->Name; imp++) {
        if (_stricmp((char *)(base + imp->Name), "d3d9.dll")) continue;
        IMAGE_THUNK_DATA *names = (void *)(base + (imp->OriginalFirstThunk ? imp->OriginalFirstThunk : imp->FirstThunk));
        IMAGE_THUNK_DATA *iat = (void *)(base + imp->FirstThunk);
        for (; names->u1.AddressOfData; names++, iat++) {
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal)) continue;
            IMAGE_IMPORT_BY_NAME *ibn = (void *)(base + names->u1.AddressOfData);
            if (strcmp((char *)ibn->Name, "Direct3DCreate9")) continue;
            DWORD old; VirtualProtect(&iat->u1.Function, 4, PAGE_READWRITE, &old);
            o_create9 = (pD3DCreate9)iat->u1.Function; iat->u1.Function = (ULONG_PTR)h_create9;
            VirtualProtect(&iat->u1.Function, 4, old, &old);
            CreateThread(NULL, 0, h_monitor, NULL, 0, NULL);
            lg("hitch: logger installed (> %d ms frames, main thread %04lx)", HITCH_MS, h_main_tid);
            return;
        }
    }
    lg("hitch: Direct3DCreate9 import not found, logger NOT installed");
}
