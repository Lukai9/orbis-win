/* ---- bltrace: one-session stutter recorder (build with -DTRACE).
 * Files next to the exe:
 *   bltrace_frames.csv  one line per frame (time, frame time, Present time,
 *                       draws, resource/shader creation, file reads)
 *   bltrace.log         file opens, slow reads, DLL loads, every frame over
 *                       TR_HITCH_MS with the threads that used CPU and the
 *                       file reads during it, 10 s CPU windows, minute stats
 * Everything is formatted into memory and written by the monitor thread
 * once a second, so the game threads never wait on the log files.
 * Hooks: exe imports (kernel32 CreateFileA/W, ReadFile, GetOverlappedResult,
 * CloseHandle, LoadLibraryA/W; d3d9 Direct3DCreate9) and the D3D9 device
 * vtable (Present, Create*, Draw*, UpdateTexture). */
#include <d3d9.h>
#include <tlhelp32.h>
#define TR_HITCH_MS 50
#define TR_SLOWREAD_US 4000

static LARGE_INTEGER tr_qf; static LONGLONG tr_t0;
static LONGLONG tr_now(void) { LARGE_INTEGER a; QueryPerformanceCounter(&a); return a.QuadPart * 1000000 / tr_qf.QuadPart - tr_t0; }
static DWORD tr_main_tid; static volatile DWORD tr_render_tid;

/* ---------- text buffers, flushed by the monitor */
typedef struct { CRITICAL_SECTION cs; char *buf; int len, cap; LONG dropped; HANDLE f; } TrOut;
static TrOut tr_log, tr_csv;
static void tr_out_init(TrOut *o, const char *name, int cap)
{
    InitializeCriticalSection(&o->cs); o->buf = HeapAlloc(GetProcessHeap(), 0, cap); o->cap = cap;
    o->f = CreateFileA(name, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
}
static void tr_put(TrOut *o, const char *fmt, ...)
{
    char b[700]; va_list a; va_start(a, fmt); int n = _vsnprintf(b, sizeof b - 2, fmt, a); va_end(a);
    if (n < 0) n = sizeof b - 2;
    b[n++] = '\r'; b[n++] = '\n';
    EnterCriticalSection(&o->cs);
    if (o->buf && o->len + n <= o->cap) { memcpy(o->buf + o->len, b, n); o->len += n; } else o->dropped++;
    LeaveCriticalSection(&o->cs);
}
static void tr_flush(TrOut *o)
{
    static char *tmp; static int tmpcap;
    EnterCriticalSection(&o->cs);
    int n = o->len;
    if (n > tmpcap) { tmp = tmp ? HeapReAlloc(GetProcessHeap(), 0, tmp, n) : HeapAlloc(GetProcessHeap(), 0, n); tmpcap = n; }
    if (n) memcpy(tmp, o->buf, n);
    o->len = 0;
    LeaveCriticalSection(&o->cs);
    DWORD w; if (n && o->f != INVALID_HANDLE_VALUE) WriteFile(o->f, tmp, n, &w, NULL);
}
#define TL(...) tr_put(&tr_log, __VA_ARGS__)

/* ---------- handle -> file name */
#define TR_HN 8192
typedef struct { HANDLE h; const char *name; } TrHn;
static TrHn tr_hn[TR_HN]; static CRITICAL_SECTION tr_hn_cs;
static char *tr_arena; static int tr_arena_len;
#define TR_ARENA (4 << 20)
static const char *tr_intern(const char *s)
{
    int n = (int)strlen(s); if (n > 160) { s += n - 160; n = 160; }
    if (!tr_arena || tr_arena_len + n + 1 > TR_ARENA) return "?";
    char *p = tr_arena + tr_arena_len; memcpy(p, s, n + 1); tr_arena_len += n + 1; return p;
}
static void tr_hn_set(HANDLE h, const char *name)
{
    EnterCriticalSection(&tr_hn_cs);
    unsigned i = ((ULONG_PTR)h >> 2) % TR_HN;
    for (int k = 0; k < TR_HN; k++, i = (i + 1) % TR_HN)
        if (!tr_hn[i].h || tr_hn[i].h == h || tr_hn[i].h == (HANDLE)-1) { tr_hn[i].h = h; tr_hn[i].name = tr_intern(name); break; }
    LeaveCriticalSection(&tr_hn_cs);
}
static const char *tr_hn_get(HANDLE h)
{
    unsigned i = ((ULONG_PTR)h >> 2) % TR_HN;
    for (int k = 0; k < 64; k++, i = (i + 1) % TR_HN) { if (tr_hn[i].h == h) return tr_hn[i].name; if (!tr_hn[i].h) break; }
    return NULL;
}
static void tr_hn_del(HANDLE h)
{
    unsigned i = ((ULONG_PTR)h >> 2) % TR_HN;
    for (int k = 0; k < 64; k++, i = (i + 1) % TR_HN) { if (tr_hn[i].h == h) { EnterCriticalSection(&tr_hn_cs); if (tr_hn[i].h == h) tr_hn[i].h = (HANDLE)-1; LeaveCriticalSection(&tr_hn_cs); return; } if (!tr_hn[i].h) return; }
}

/* ---------- file operation ring (for "what was read during this hitch") */
#define TR_OPS 16384
typedef struct { volatile LONG seq; LONGLONG t0, t1; const char *name; DWORD bytes, tid; char kind; } TrOp;
static TrOp tr_ops[TR_OPS]; static volatile LONG tr_ops_head;
static void tr_op(char kind, LONGLONG t0, LONGLONG t1, const char *name, DWORD bytes)
{
    LONG i = InterlockedIncrement(&tr_ops_head) - 1; TrOp *o = &tr_ops[i % TR_OPS];
    o->seq = 0; o->t0 = t0; o->t1 = t1; o->name = name; o->bytes = bytes; o->tid = GetCurrentThreadId(); o->kind = kind;
    o->seq = i + 1;
}

/* ---------- per-frame counters, swapped at Present */
static volatile LONG c_reads, c_read_kb, c_read_us, c_opens, c_open_us;
static volatile LONG c_vs, c_ps, c_sh_us, c_tex, c_buf, c_cr_us, c_decl, c_upd, c_draws;

/* ---------- kernel32 hooks */
typedef HANDLE (WINAPI *pCFA)(LPCSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
typedef HANDLE (WINAPI *pCFW)(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
typedef BOOL (WINAPI *pRF)(HANDLE, LPVOID, DWORD, LPDWORD, LPOVERLAPPED);
typedef BOOL (WINAPI *pGOR)(HANDLE, LPOVERLAPPED, LPDWORD, BOOL);
typedef BOOL (WINAPI *pCH)(HANDLE);
typedef HMODULE (WINAPI *pLLA)(LPCSTR); typedef HMODULE (WINAPI *pLLW)(LPCWSTR);
static pCFA o_cfa; static pCFW o_cfw; static pRF o_rf; static pGOR o_gor; static pCH o_ch; static pLLA o_lla; static pLLW o_llw;

static void tr_opened(HANDLE r, const char *name, LONGLONG t0)
{
    LONGLONG t1 = tr_now();
    InterlockedIncrement(&c_opens); InterlockedExchangeAdd(&c_open_us, (LONG)(t1 - t0));
    const char *nm = "?";
    if (r != INVALID_HANDLE_VALUE) { tr_hn_set(r, name); nm = tr_hn_get(r); if (!nm) nm = "?"; }
    tr_op('O', t0, t1, nm, 0);
    TL("%.3f open %04lx %.1fms %s %s", t0 / 1e6, GetCurrentThreadId(), (t1 - t0) / 1e3, r == INVALID_HANDLE_VALUE ? "FAIL" : "ok", name);
}
static HANDLE WINAPI t_cfa(LPCSTR n, DWORD a, DWORD s, LPSECURITY_ATTRIBUTES sa, DWORD c, DWORD f, HANDLE t)
{
    LONGLONG t0 = tr_now(); HANDLE r = o_cfa(n, a, s, sa, c, f, t); DWORD e = GetLastError();
    tr_opened(r, n ? n : "(null)", t0); SetLastError(e); return r;
}
static HANDLE WINAPI t_cfw(LPCWSTR n, DWORD a, DWORD s, LPSECURITY_ATTRIBUTES sa, DWORD c, DWORD f, HANDLE t)
{
    LONGLONG t0 = tr_now(); HANDLE r = o_cfw(n, a, s, sa, c, f, t); DWORD e = GetLastError();
    char b[400]; if (!n || !WideCharToMultiByte(CP_UTF8, 0, n, -1, b, sizeof b, NULL, NULL)) strcpy(b, "?");
    tr_opened(r, b, t0); SetLastError(e); return r;
}
static void tr_read_done(char kind, HANDLE h, LONGLONG t0, DWORD bytes)
{
    LONGLONG t1 = tr_now(); const char *nm = tr_hn_get(h);
    InterlockedIncrement(&c_reads); InterlockedExchangeAdd(&c_read_kb, bytes >> 10); InterlockedExchangeAdd(&c_read_us, (LONG)(t1 - t0));
    tr_op(kind, t0, t1, nm, bytes);
    if (t1 - t0 >= TR_SLOWREAD_US)
        TL("%.3f slow%s %04lx %.1fms %luKB %s", t0 / 1e6, kind == 'W' ? "wait" : "read", GetCurrentThreadId(), (t1 - t0) / 1e3, bytes >> 10, nm ? nm : "?");
}
static BOOL WINAPI t_rf(HANDLE h, LPVOID b, DWORD n, LPDWORD rd, LPOVERLAPPED ov)
{
    LONGLONG t0 = tr_now(); BOOL r = o_rf(h, b, n, rd, ov); DWORD e = GetLastError();
    tr_read_done(ov ? 'A' : 'R', h, t0, r && rd ? *rd : (ov ? n : 0)); SetLastError(e); return r;
}
static BOOL WINAPI t_gor(HANDLE h, LPOVERLAPPED ov, LPDWORD n, BOOL wait)
{
    LONGLONG t0 = tr_now(); BOOL r = o_gor(h, ov, n, wait); DWORD e = GetLastError();
    if (tr_now() - t0 >= 500) tr_read_done('W', h, t0, 0);
    SetLastError(e); return r;
}
static BOOL WINAPI t_ch(HANDLE h) { tr_hn_del(h); return o_ch(h); }
static HMODULE WINAPI t_lla(LPCSTR n)
{
    LONGLONG t0 = tr_now(); HMODULE r = o_lla(n); DWORD e = GetLastError();
    TL("%.3f loadlibrary %04lx %.1fms %s", t0 / 1e6, GetCurrentThreadId(), (tr_now() - t0) / 1e3, n ? n : "?"); tr_op('L', t0, tr_now(), "LoadLibrary", 0);
    SetLastError(e); return r;
}
static HMODULE WINAPI t_llw(LPCWSTR n)
{
    LONGLONG t0 = tr_now(); HMODULE r = o_llw(n); DWORD e = GetLastError();
    char b[300]; if (!n || !WideCharToMultiByte(CP_UTF8, 0, n, -1, b, sizeof b, NULL, NULL)) strcpy(b, "?");
    TL("%.3f loadlibrary %04lx %.1fms %s", t0 / 1e6, GetCurrentThreadId(), (tr_now() - t0) / 1e3, b); tr_op('L', t0, tr_now(), "LoadLibrary", 0);
    SetLastError(e); return r;
}

/* ---------- D3D9 device hooks */
typedef HRESULT (WINAPI *pPresent)(IDirect3DDevice9 *, const RECT *, const RECT *, HWND, const RGNDATA *);
typedef HRESULT (WINAPI *pCreateDevice)(IDirect3D9 *, UINT, D3DDEVTYPE, HWND, DWORD, D3DPRESENT_PARAMETERS *, IDirect3DDevice9 **);
typedef IDirect3D9 *(WINAPI *pD3DCreate9)(UINT);
typedef HRESULT (WINAPI *pCreateShader)(IDirect3DDevice9 *, const DWORD *, void **);
typedef HRESULT (WINAPI *pCreateTex)(IDirect3DDevice9 *, UINT, UINT, UINT, DWORD, D3DFORMAT, D3DPOOL, void **, HANDLE *);
typedef HRESULT (WINAPI *pCreateVol)(IDirect3DDevice9 *, UINT, UINT, UINT, UINT, DWORD, D3DFORMAT, D3DPOOL, void **, HANDLE *);
typedef HRESULT (WINAPI *pCreateCube)(IDirect3DDevice9 *, UINT, UINT, DWORD, D3DFORMAT, D3DPOOL, void **, HANDLE *);
typedef HRESULT (WINAPI *pCreateVB)(IDirect3DDevice9 *, UINT, DWORD, DWORD, D3DPOOL, void **, HANDLE *);
typedef HRESULT (WINAPI *pCreateIB)(IDirect3DDevice9 *, UINT, DWORD, D3DFORMAT, D3DPOOL, void **, HANDLE *);
typedef HRESULT (WINAPI *pCreateDecl)(IDirect3DDevice9 *, const D3DVERTEXELEMENT9 *, void **);
typedef HRESULT (WINAPI *pUpdTex)(IDirect3DDevice9 *, void *, void *);
typedef HRESULT (WINAPI *pDP)(IDirect3DDevice9 *, D3DPRIMITIVETYPE, UINT, UINT);
typedef HRESULT (WINAPI *pDIP)(IDirect3DDevice9 *, D3DPRIMITIVETYPE, INT, UINT, UINT, UINT, UINT);
static pPresent o_present; static pCreateDevice o_createdevice; static pD3DCreate9 o_create9;
static pCreateShader o_cvs, o_cps; static pCreateTex o_ctex; static pCreateVol o_cvol; static pCreateCube o_ccube;
static pCreateVB o_cvb; static pCreateIB o_cib; static pCreateDecl o_cdecl; static pUpdTex o_upd; static pDP o_dp; static pDIP o_dip;

#define TR_FR 8192
typedef struct { volatile LONG seq; LONGLONG t, dt, pres; LONG draws, vs, ps, sh_us, tex, buf, cr_us, decl, upd, reads, read_kb, read_us, opens, open_us; } TrFrame;
static TrFrame tr_fr[TR_FR]; static volatile LONG tr_fr_head; static LONGLONG tr_last_present;
static volatile LONGLONG tr_last_present_pub;

static HRESULT WINAPI t_present(IDirect3DDevice9 *d, const RECT *a, const RECT *b, HWND w, const RGNDATA *r)
{
    LONGLONG t0 = tr_now(); HRESULT hr = o_present(d, a, b, w, r); LONGLONG t1 = tr_now();
    tr_render_tid = GetCurrentThreadId();
    LONG i = tr_fr_head; TrFrame *f = &tr_fr[i % TR_FR];
    f->seq = 0; f->t = t1; f->dt = tr_last_present ? t1 - tr_last_present : 0; f->pres = t1 - t0;
    f->draws = InterlockedExchange(&c_draws, 0); f->vs = InterlockedExchange(&c_vs, 0); f->ps = InterlockedExchange(&c_ps, 0);
    f->sh_us = InterlockedExchange(&c_sh_us, 0); f->tex = InterlockedExchange(&c_tex, 0); f->buf = InterlockedExchange(&c_buf, 0);
    f->cr_us = InterlockedExchange(&c_cr_us, 0); f->decl = InterlockedExchange(&c_decl, 0); f->upd = InterlockedExchange(&c_upd, 0);
    f->reads = InterlockedExchange(&c_reads, 0); f->read_kb = InterlockedExchange(&c_read_kb, 0); f->read_us = InterlockedExchange(&c_read_us, 0);
    f->opens = InterlockedExchange(&c_opens, 0); f->open_us = InterlockedExchange(&c_open_us, 0);
    f->seq = i + 1; tr_fr_head = i + 1;
    tr_last_present = t1; tr_last_present_pub = t1;
    return hr;
}
static HRESULT WINAPI t_cvs(IDirect3DDevice9 *d, const DWORD *f, void **o) { LONGLONG t = tr_now(); HRESULT r = o_cvs(d, f, o); InterlockedIncrement(&c_vs); InterlockedExchangeAdd(&c_sh_us, (LONG)(tr_now() - t)); return r; }
static HRESULT WINAPI t_cps(IDirect3DDevice9 *d, const DWORD *f, void **o) { LONGLONG t = tr_now(); HRESULT r = o_cps(d, f, o); InterlockedIncrement(&c_ps); InterlockedExchangeAdd(&c_sh_us, (LONG)(tr_now() - t)); return r; }
static HRESULT WINAPI t_ctex(IDirect3DDevice9 *d, UINT w, UINT h, UINT l, DWORD u, D3DFORMAT f, D3DPOOL p, void **o, HANDLE *s)
{ LONGLONG t = tr_now(); HRESULT r = o_ctex(d, w, h, l, u, f, p, o, s); InterlockedIncrement(&c_tex); InterlockedExchangeAdd(&c_cr_us, (LONG)(tr_now() - t)); return r; }
static HRESULT WINAPI t_cvol(IDirect3DDevice9 *d, UINT w, UINT h, UINT dp, UINT l, DWORD u, D3DFORMAT f, D3DPOOL p, void **o, HANDLE *s)
{ LONGLONG t = tr_now(); HRESULT r = o_cvol(d, w, h, dp, l, u, f, p, o, s); InterlockedIncrement(&c_tex); InterlockedExchangeAdd(&c_cr_us, (LONG)(tr_now() - t)); return r; }
static HRESULT WINAPI t_ccube(IDirect3DDevice9 *d, UINT e, UINT l, DWORD u, D3DFORMAT f, D3DPOOL p, void **o, HANDLE *s)
{ LONGLONG t = tr_now(); HRESULT r = o_ccube(d, e, l, u, f, p, o, s); InterlockedIncrement(&c_tex); InterlockedExchangeAdd(&c_cr_us, (LONG)(tr_now() - t)); return r; }
static HRESULT WINAPI t_cvb(IDirect3DDevice9 *d, UINT n, DWORD u, DWORD fvf, D3DPOOL p, void **o, HANDLE *s)
{ LONGLONG t = tr_now(); HRESULT r = o_cvb(d, n, u, fvf, p, o, s); InterlockedIncrement(&c_buf); InterlockedExchangeAdd(&c_cr_us, (LONG)(tr_now() - t)); return r; }
static HRESULT WINAPI t_cib(IDirect3DDevice9 *d, UINT n, DWORD u, D3DFORMAT f, D3DPOOL p, void **o, HANDLE *s)
{ LONGLONG t = tr_now(); HRESULT r = o_cib(d, n, u, f, p, o, s); InterlockedIncrement(&c_buf); InterlockedExchangeAdd(&c_cr_us, (LONG)(tr_now() - t)); return r; }
static HRESULT WINAPI t_cdecl(IDirect3DDevice9 *d, const D3DVERTEXELEMENT9 *e, void **o) { HRESULT r = o_cdecl(d, e, o); InterlockedIncrement(&c_decl); return r; }
static HRESULT WINAPI t_upd(IDirect3DDevice9 *d, void *a, void *b) { HRESULT r = o_upd(d, a, b); InterlockedIncrement(&c_upd); return r; }
static HRESULT WINAPI t_dp(IDirect3DDevice9 *d, D3DPRIMITIVETYPE t, UINT a, UINT b) { c_draws++; return o_dp(d, t, a, b); }
static HRESULT WINAPI t_dip(IDirect3DDevice9 *d, D3DPRIMITIVETYPE t, INT a, UINT b, UINT c, UINT e, UINT f) { c_draws++; return o_dip(d, t, a, b, c, e, f); }

static void tr_slot(void **vt, int slot, void *fn, void **orig)
{
    if (vt[slot] == fn) return;
    DWORD old; VirtualProtect(&vt[slot], sizeof(void *), PAGE_EXECUTE_READWRITE, &old);
    *orig = vt[slot]; vt[slot] = fn;
    VirtualProtect(&vt[slot], sizeof(void *), old, &old);
}
static HRESULT WINAPI t_createdevice(IDirect3D9 *self, UINT ad, D3DDEVTYPE t, HWND w, DWORD f, D3DPRESENT_PARAMETERS *pp, IDirect3DDevice9 **out)
{
    HRESULT hr = o_createdevice(self, ad, t, w, f, pp, out);
    if (SUCCEEDED(hr) && out && *out) {
        void **vt = *(void ***)*out;
        tr_slot(vt, 17, t_present, (void **)&o_present);
        tr_slot(vt, 23, t_ctex, (void **)&o_ctex); tr_slot(vt, 24, t_cvol, (void **)&o_cvol); tr_slot(vt, 25, t_ccube, (void **)&o_ccube);
        tr_slot(vt, 26, t_cvb, (void **)&o_cvb); tr_slot(vt, 27, t_cib, (void **)&o_cib); tr_slot(vt, 31, t_upd, (void **)&o_upd);
        tr_slot(vt, 81, t_dp, (void **)&o_dp); tr_slot(vt, 82, t_dip, (void **)&o_dip); tr_slot(vt, 86, t_cdecl, (void **)&o_cdecl);
        tr_slot(vt, 91, t_cvs, (void **)&o_cvs); tr_slot(vt, 106, t_cps, (void **)&o_cps);
        TL("%.3f d3d9 device %p hooked (%ux%u, flags %lx)", tr_now() / 1e6, *out, pp ? pp->BackBufferWidth : 0, pp ? pp->BackBufferHeight : 0, f);
    }
    return hr;
}
static IDirect3D9 *WINAPI t_create9(UINT v)
{
    IDirect3D9 *d = o_create9(v);
    if (d) tr_slot(*(void ***)d, 16, t_createdevice, (void **)&o_createdevice);
    return d;
}

/* ---------- threads: CPU time per thread */
#define TR_TH 256
typedef struct { DWORD tid, start; HANDLE h; ULONGLONG w, a, b; int seen; } TrTh;
static TrTh tr_th[TR_TH]; static int tr_nth;
static const char *tr_where(DWORD a, char *buf, int n)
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
typedef LONG (WINAPI *pNtQIT)(HANDLE, int, void *, ULONG, ULONG *);
static void tr_threads_refresh(void)
{
    static pNtQIT qit; if (!qit) qit = (pNtQIT)GetProcAddress(GetModuleHandleA("ntdll.dll"), "NtQueryInformationThread");
    HANDLE sn = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (sn == INVALID_HANDLE_VALUE) return;
    for (int i = 0; i < tr_nth; i++) tr_th[i].seen = 0;
    THREADENTRY32 te; te.dwSize = sizeof te;
    for (BOOL ok = Thread32First(sn, &te); ok; ok = Thread32Next(sn, &te)) {
        if (te.th32OwnerProcessID != GetCurrentProcessId()) continue;
        int i; for (i = 0; i < tr_nth && tr_th[i].tid != te.th32ThreadID; i++) ;
        if (i == tr_nth) {
            if (tr_nth == TR_TH) continue;
            HANDLE h = OpenThread(THREAD_QUERY_INFORMATION | THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, te.th32ThreadID);
            if (!h) continue;
            DWORD start = 0; if (qit) qit(h, 9, &start, sizeof start, NULL);
            tr_th[i].tid = te.th32ThreadID; tr_th[i].h = h; tr_th[i].start = start; tr_th[i].w = tr_th[i].a = tr_th[i].b = 0; tr_nth++;
            char w[96]; TL("%.3f thread %04lx start %s%s", tr_now() / 1e6, te.th32ThreadID, tr_where(start, w, sizeof w),
                           te.th32ThreadID == tr_main_tid ? " (game main)" : "");
        }
        tr_th[i].seen = 1;
    }
    CloseHandle(sn);
    for (int i = 0; i < tr_nth; ) {          /* drop finished threads */
        if (!tr_th[i].seen) { CloseHandle(tr_th[i].h); tr_th[i] = tr_th[--tr_nth]; } else i++;
    }
}
static ULONGLONG tr_cpu(HANDLE h)
{
    FILETIME c, e, k, u;
    if (!GetThreadTimes(h, &c, &e, &k, &u)) return 0;
    return ((((ULONGLONG)k.dwHighDateTime << 32) | k.dwLowDateTime) + (((ULONGLONG)u.dwHighDateTime << 32) | u.dwLowDateTime)) / 10;   /* us */
}
/* which = 0: hitch start (a), 1: now (b), 2: 10 s window start (w) */
static LONG tr_snap(int which)
{
    LONGLONG t0 = tr_now();
    for (int i = 0; i < tr_nth; i++) { ULONGLONG v = tr_cpu(tr_th[i].h); if (which == 1) tr_th[i].b = v; else if (which == 2) tr_th[i].w = v; else tr_th[i].a = v; }
    return (LONG)(tr_now() - t0);
}
static const char *tr_role(DWORD tid)
{
    return tid == tr_main_tid ? "MAIN " : tid == tr_render_tid ? "RENDER " : "";
}
/* top threads by CPU between snapshot a and b over 'us' microseconds */
#define TR_BASE(t) (window ? (t)->w : (t)->a)
static void tr_top(char *out, int n, LONGLONG us, int max, int window)
{
    int idx[TR_TH], k = 0; for (int i = 0; i < tr_nth; i++) if (TR_BASE(&tr_th[i]) && tr_th[i].b > TR_BASE(&tr_th[i])) idx[k++] = i;
    for (int x = 1; x < k; x++) for (int y = x; y > 0 && tr_th[idx[y]].b - TR_BASE(&tr_th[idx[y]]) > tr_th[idx[y - 1]].b - TR_BASE(&tr_th[idx[y - 1]]); y--) { int s = idx[y]; idx[y] = idx[y - 1]; idx[y - 1] = s; }
    ULONGLONG tot = 0; for (int x = 0; x < k; x++) tot += tr_th[idx[x]].b - TR_BASE(&tr_th[idx[x]]);
    int o = snprintf(out, n, "total %.0f%% |", us ? 100.0 * tot / us : 0);
    for (int x = 0; x < k && x < max && o < n - 80; x++) {
        TrTh *t = &tr_th[idx[x]]; char w[96];
        o += snprintf(out + o, n - o, " %s%04lx %s %.0f%%", tr_role(t->tid), t->tid, tr_where(t->start, w, sizeof w), us ? 100.0 * (t->b - TR_BASE(t)) / us : 0);
    }
}
static void tr_sample(DWORD tid, char *out, int n)
{
    int i; for (i = 0; i < tr_nth && tr_th[i].tid != tid; i++) ;
    if (i == tr_nth) { snprintf(out, n, "-"); return; }
    HANDLE th = tr_th[i].h; LONGLONG t0 = tr_now();
    if (SuspendThread(th) == (DWORD)-1) { snprintf(out, n, "suspend failed"); return; }
    CONTEXT c; c.ContextFlags = CONTEXT_CONTROL; DWORD eip = 0, r1 = 0, r2 = 0;
    if (GetThreadContext(th, &c)) {
        DWORD ebp = c.Ebp, esp = c.Esp, f[2]; eip = c.Eip;
        if (ebp >= esp && ebp < esp + 0x100000 && !(ebp & 3) && ReadProcessMemory(GetCurrentProcess(), (void *)(ULONG_PTR)ebp, f, 8, NULL)) {
            r1 = f[1]; DWORD e2 = f[0];
            if (e2 > ebp && e2 < esp + 0x100000 && !(e2 & 3) && ReadProcessMemory(GetCurrentProcess(), (void *)(ULONG_PTR)e2, f, 8, NULL)) r2 = f[1];
        }
    }
    ResumeThread(th);
    char w0[96], w1[96], w2[96];
    snprintf(out, n, "%s <- %s <- %s (sample cost %.0fms)", tr_where(eip, w0, sizeof w0), tr_where(r1, w1, sizeof w1), tr_where(r2, w2, sizeof w2), (tr_now() - t0) / 1e3);
}

#ifdef MAINWATCH
#include "mainwatch.inc"
#endif
/* ---------- monitor */
static void tr_hitch_io(LONGLONG from, LONGLONG to, char *out, int n)
{
    LONG head = tr_ops_head; int o = 0, shown = 0, reads = 0, opens = 0; DWORD kb = 0; LONGLONG busy = 0;
    char list[400]; list[0] = 0;
    for (LONG i = head - 1; i >= 0 && i >= head - TR_OPS; i--) {
        TrOp *op = &tr_ops[i % TR_OPS];
        if (op->seq != i + 1) continue;
        if (op->t1 < from - 2000000) break;  /* ring is roughly in time order */
        if (op->t1 < from || op->t0 > to) continue;
        if (op->kind == 'O') opens++; else if (op->kind != 'L') { reads++; kb += op->bytes >> 10; }
        busy += op->t1 - op->t0;
        if (shown < 4 && o < (int)sizeof list - 120 && op->t1 - op->t0 >= 2000) {
            const char *nm = op->name ? op->name : "?"; const char *s = strrchr(nm, '\\'); s = s ? s + 1 : nm;
            o += snprintf(list + o, sizeof list - o, " [%c %04lx %.0fms %luKB %s]", op->kind, op->tid, (op->t1 - op->t0) / 1e3, op->bytes >> 10, s);
            shown++;
        }
    }
    snprintf(out, n, "opens %d reads %d %luKB io-time %.0fms%s", opens, reads, kb, busy / 1e3, list);
}
static DWORD WINAPI tr_monitor(void *p)
{
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    LONG fr_done = 0, hitch_no = 0, min_frames = 0, min_hitches = 0; LONGLONG min_hitch_ms = 0, min_start = tr_now();
    LONGLONG last_flush = tr_now(), last_refresh = -20000000, last_win = tr_now(), snap_at = 0, snap_t = 0; int sampled = 0, have_win = 0;
    char line[700], top[500], io[500], s1[260], s2[260], mw1[260], mw2[700];
    tr_put(&tr_csv, "t_s,frame_ms,present_ms,draws,vs,ps,shader_create_ms,textures,buffers,create_ms,decls,update_tex,reads,read_kb,read_ms,opens,open_ms");
    for (;;) {
        Sleep(5);
        LONGLONG now = tr_now(), lastp = tr_last_present_pub;
        if (now - last_refresh > 10000000) {
            tr_threads_refresh();
            LONGLONG span = now - last_win;
            if (have_win) {
                LONG cost = tr_snap(1); tr_top(top, sizeof top, span, 8, 1);
                TL("%.3f cpu10s (snapshot %ldus, %d threads) %s", now / 1e6, cost, tr_nth, top);
            }
            tr_snap(2); last_win = tr_now(); last_refresh = now; have_win = 1;
        }
        /* a frame is late: CPU snapshot at 40 ms, one code sample at 150 ms */
        if (lastp && !snap_at && now - lastp > 40000) { tr_snap(0); snap_at = lastp; snap_t = tr_now(); sampled = 0; s1[0] = s2[0] = 0;
#ifdef MAINWATCH
            mw_snapshot(); mw_state(mw1, sizeof mw1);
#endif
        }
        if (snap_at && snap_at == lastp && !sampled && now - lastp > 150000) {
#ifdef MAINWATCH
            mw_state(s1, sizeof s1); s2[0] = 0;     /* no SuspendThread: on the PS4 it only shows the last syscall */
#else
            tr_sample(tr_main_tid, s1, sizeof s1);
            if (tr_render_tid && tr_render_tid != tr_main_tid) tr_sample(tr_render_tid, s2, sizeof s2);
#endif
            sampled = 1;
        }
        /* new frames */
        LONG head = tr_fr_head;
        for (; fr_done < head; fr_done++) {
            TrFrame *f = &tr_fr[fr_done % TR_FR];
            if (f->seq != fr_done + 1) continue;
            tr_put(&tr_csv, "%.3f,%.1f,%.1f,%ld,%ld,%ld,%.1f,%ld,%ld,%.1f,%ld,%ld,%ld,%ld,%.1f,%ld,%.1f",
                   f->t / 1e6, f->dt / 1e3, f->pres / 1e3, f->draws, f->vs, f->ps, f->sh_us / 1e3, f->tex, f->buf, f->cr_us / 1e3,
                   f->decl, f->upd, f->reads, f->read_kb, f->read_us / 1e3, f->opens, f->open_us / 1e3);
            min_frames++;
            if (f->dt >= TR_HITCH_MS * 1000) {
                hitch_no++; min_hitches++; min_hitch_ms += f->dt / 1000;
                LONGLONG from = f->t - f->dt;
                if (snap_at && snap_at <= from + 1000) { tr_snap(1); LONGLONG sp = tr_now() - snap_t; tr_top(top, sizeof top, sp > 0 ? sp : 1, 6, 0); }
                else snprintf(top, sizeof top, "(no snapshot)");
                tr_hitch_io(from, f->t, io, sizeof io);
                snprintf(line, sizeof line, "%.3f HITCH #%ld %.0fms present %.1fms draws %ld | create vs %ld ps %ld (%.1fms) tex %ld buf %ld (%.1fms) | io %s | cpu %s",
                         from / 1e6, hitch_no, f->dt / 1e3, f->pres / 1e3, f->draws, f->vs, f->ps, f->sh_us / 1e3, f->tex, f->buf, f->cr_us / 1e3, io, top);
                TL("%s", line);
#ifdef MAINWATCH
                if (snap_at && snap_at <= from + 1000) {
                    mw_report(mw2, sizeof mw2);
                    TL("      at 40ms: %s", mw1);
                    if (sampled) TL("      at 150ms: %s", s1);
                    TL("      %s", mw2);
                }
#else
                if (sampled && snap_at <= from + 1000) TL("      sample main: %s | render: %s", s1, s2[0] ? s2 : "-");
#endif
                snap_at = 0; sampled = 0;
            } else if (snap_at && snap_at < f->t) snap_at = 0;
        }
        if (now - min_start >= 60000000) {
            SYSTEMTIME st; GetLocalTime(&st);
            TL("%.3f minute (clock %02d:%02d:%02d): %.1f fps, %ld hitches, %lld ms in hitches, log dropped %ld/%ld",
               now / 1e6, st.wHour, st.wMinute, st.wSecond, min_frames * 1e6 / (now - min_start), min_hitches, min_hitch_ms, tr_log.dropped, tr_csv.dropped);
#ifdef NEGCACHE
            { char nb[300]; negcache_stats(nb, sizeof nb); TL("%.3f %s", now / 1e6, nb); }
#endif
            min_start = now; min_frames = 0; min_hitches = 0; min_hitch_ms = 0;
        }
        if (now - last_flush >= 1000000) { tr_flush(&tr_log); tr_flush(&tr_csv); last_flush = now; }
    }
}

static int tr_iat(const char *dll, const char *fn, void *hook, void **orig)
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
static void trace_install(void)
{
    QueryPerformanceFrequency(&tr_qf); tr_t0 = 0; tr_t0 = tr_now();
    tr_main_tid = GetCurrentThreadId();
    InitializeCriticalSection(&tr_hn_cs);
    tr_arena = VirtualAlloc(NULL, TR_ARENA, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    tr_out_init(&tr_log, "bltrace.log", 8 << 20);
    tr_out_init(&tr_csv, "bltrace_frames.csv", 4 << 20);
    SYSTEMTIME st; GetLocalTime(&st);
    TL("bltrace 1: start clock %04d-%02d-%02d %02d:%02d:%02d, main thread %04lx, hitch >= %d ms, slow read >= %d ms",
       st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, tr_main_tid, TR_HITCH_MS, TR_SLOWREAD_US / 1000);
    int ok = 0;
    ok += tr_iat("d3d9.dll", "Direct3DCreate9", t_create9, (void **)&o_create9);
    ok += tr_iat("KERNEL32.dll", "CreateFileA", t_cfa, (void **)&o_cfa);
    ok += tr_iat("KERNEL32.dll", "CreateFileW", t_cfw, (void **)&o_cfw);
    ok += tr_iat("KERNEL32.dll", "ReadFile", t_rf, (void **)&o_rf);
    ok += tr_iat("KERNEL32.dll", "GetOverlappedResult", t_gor, (void **)&o_gor);
    ok += tr_iat("KERNEL32.dll", "CloseHandle", t_ch, (void **)&o_ch);
    ok += tr_iat("KERNEL32.dll", "LoadLibraryA", t_lla, (void **)&o_lla);
    ok += tr_iat("KERNEL32.dll", "LoadLibraryW", t_llw, (void **)&o_llw);
    TL("bltrace: %d of 8 imports hooked (d3d9 %s, CreateFileA %s, CreateFileW %s, ReadFile %s, GetOverlappedResult %s, CloseHandle %s, LoadLibraryA %s, LoadLibraryW %s)",
       ok, o_create9 ? "y" : "n", o_cfa ? "y" : "n", o_cfw ? "y" : "n", o_rf ? "y" : "n", o_gor ? "y" : "n", o_ch ? "y" : "n", o_lla ? "y" : "n", o_llw ? "y" : "n");
    lg("bltrace: %d of 8 imports hooked, logging to bltrace.log / bltrace_frames.csv", ok);
#ifdef MAINWATCH
    mainwatch_install();
#endif
    CreateThread(NULL, 0, tr_monitor, NULL, 0, NULL);
}
