/* ---- negcache: remember game data files that do not exist.
 * Unreal looks for every package in several folders and with several
 * extensions, thousands of times (DareStudio.uax: 7 paths x 1346 in one
 * mission). A failed open costs ~0.8 ms in Wine on the PS4 (case-insensitive
 * directory scan), so loading spends whole seconds on the main thread
 * failing to find files. Here a read-only OPEN_EXISTING open or attribute
 * query that failed with "file/path not found" for a path inside the game
 * folder is remembered, and the next identical query fails at once with the
 * same error. Never cached: writes or creates, saves, .ini/.sav/.log/.txt/
 * .cfg, anything outside the game folder. Any write, create, delete, move,
 * copy or directory change inside the game folder clears the cache.
 * Hooks the exe's kernel32 imports; install before trace_install. */
#define NC_N 65536
static unsigned long long nc_key[NC_N]; static DWORD nc_err[NC_N];
static CRITICAL_SECTION nc_cs; static char nc_root[MAX_PATH]; static int nc_rootlen, nc_on;
static volatile LONG nc_hits, nc_added, nc_clears, nc_full, nc_attr_calls, nc_find_calls;

static unsigned long long nc_hash(const char *s)
{
    unsigned long long h = 1469598103934665603ULL;
    for (; *s; s++) { unsigned char c = (unsigned char)*s; if (c >= 'A' && c <= 'Z') c += 32; if (c == '/') c = '\\'; h = (h ^ c) * 1099511628211ULL; }
    return h ? h : 1;
}
/* full lower-case path of p if it is cacheable, else 0 */
static int nc_norm(const char *p, char *out, int n)
{
    if (!nc_on || !p || !*p) return 0;
    char full[MAX_PATH * 2];
    DWORD k = GetFullPathNameA(p, sizeof full, full, NULL);
    if (!k || k >= sizeof full || k >= (DWORD)n) return 0;
    for (DWORD i = 0; i <= k; i++) { char c = full[i]; if (c >= 'A' && c <= 'Z') c += 32; if (c == '/') c = '\\'; out[i] = c; }
    if (strncmp(out, nc_root, nc_rootlen)) return 0;
    if (strstr(out, "\\save")) return 0;
    const char *dot = strrchr(out, '.'), *sl = strrchr(out, '\\');
    if (dot && (!sl || dot > sl)) {
        static const char *const no[] = { ".ini", ".sav", ".log", ".txt", ".cfg", ".tmp", ".bak" };
        /* except three .ini files the streamer probes 6x per UMD chunk on the
         * main thread (s11: 708 misses, 0.7 s); the game never writes them,
         * and any create in the game folder clears the cache anyway */
        static const char *const ok_ini[] = { "\\dynamicumdwin.ini", "\\dynamicflashumd.ini", "\\loc-int.ini" };
        if (!strcmp(dot, ".ini") && sl)
            for (int i = 0; i < 3; i++) if (!strcmp(sl, ok_ini[i])) return 1;
        for (int i = 0; i < 7; i++) if (!strcmp(dot, no[i])) return 0;
    }
    return 1;
}
static int nc_norm_w(LPCWSTR p, char *out, int n)
{
    char a[MAX_PATH * 2];
    if (!p || !WideCharToMultiByte(CP_UTF8, 0, p, -1, a, sizeof a, NULL, NULL)) return 0;
    return nc_norm(a, out, n);
}
static DWORD nc_lookup(const char *path)   /* error code, or 0 */
{
    unsigned long long h = nc_hash(path); DWORD e = 0;
    EnterCriticalSection(&nc_cs);
    for (unsigned i = (unsigned)h % NC_N, k = 0; k < NC_N; k++, i = (i + 1) % NC_N) {
        if (!nc_key[i]) break;
        if (nc_key[i] == h) { e = nc_err[i]; break; }
    }
    LeaveCriticalSection(&nc_cs);
    if (e) InterlockedIncrement(&nc_hits);
    return e;
}
static void nc_add(const char *path, DWORD err)
{
    if (err != ERROR_FILE_NOT_FOUND && err != ERROR_PATH_NOT_FOUND) return;
    unsigned long long h = nc_hash(path);
    EnterCriticalSection(&nc_cs);
    if (nc_added >= NC_N * 3 / 4) { nc_full++; LeaveCriticalSection(&nc_cs); return; }
    for (unsigned i = (unsigned)h % NC_N, k = 0; k < NC_N; k++, i = (i + 1) % NC_N) {
        if (nc_key[i] == h) break;
        if (!nc_key[i]) { nc_key[i] = h; nc_err[i] = err; nc_added++; break; }
    }
    LeaveCriticalSection(&nc_cs);
}
static void nc_clear(const char *why, const char *path)
{
    EnterCriticalSection(&nc_cs);
    LONG had = nc_added;
    if (had) { memset(nc_key, 0, sizeof nc_key); nc_added = 0; }
    LeaveCriticalSection(&nc_cs);
    LONG c = InterlockedIncrement(&nc_clears);
    if (had && c <= 50) lg("negcache: cleared %ld entries (%s %s)", had, why, path ? path : "");
}
/* a call that may change the game folder: clear when it touches it */
static void nc_touch(const char *why, const char *p)
{
    char n[MAX_PATH * 2];
    if (!nc_on || !p) return;
    char full[MAX_PATH * 2]; DWORD k = GetFullPathNameA(p, sizeof full, full, NULL);
    if (!k || k >= sizeof full) { nc_clear(why, p); return; }
    for (DWORD i = 0; i <= k; i++) { char c = full[i]; if (c >= 'A' && c <= 'Z') c += 32; if (c == '/') c = '\\'; n[i] = c; }
    if (!strncmp(n, nc_root, nc_rootlen)) nc_clear(why, p);
}
static int nc_readonly(DWORD access, DWORD disp)
{
    return disp == OPEN_EXISTING && !(access & (GENERIC_WRITE | GENERIC_ALL | FILE_WRITE_DATA | FILE_APPEND_DATA | DELETE | WRITE_DAC | WRITE_OWNER | FILE_WRITE_ATTRIBUTES | FILE_WRITE_EA));
}

typedef HANDLE (WINAPI *ncCFA)(LPCSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
typedef HANDLE (WINAPI *ncCFW)(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
typedef DWORD (WINAPI *ncGFA)(LPCSTR);
typedef BOOL (WINAPI *ncGFAX)(LPCSTR, GET_FILEEX_INFO_LEVELS, LPVOID);
typedef HANDLE (WINAPI *ncFFA)(LPCSTR, LPWIN32_FIND_DATAA);
typedef BOOL (WINAPI *ncPathA)(LPCSTR); typedef BOOL (WINAPI *ncPathW)(LPCWSTR);
typedef BOOL (WINAPI *ncTwoA)(LPCSTR, LPCSTR); typedef BOOL (WINAPI *ncCopyA)(LPCSTR, LPCSTR, BOOL);
typedef BOOL (WINAPI *ncCDA)(LPCSTR, LPSECURITY_ATTRIBUTES); typedef BOOL (WINAPI *ncSFA)(LPCSTR, DWORD);
static ncCFA n_cfa; static ncCFW n_cfw; static ncGFA n_gfa; static ncGFAX n_gfax; static ncFFA n_ffa;
static ncPathA n_dfa, n_rda; static ncTwoA n_mfa; static ncCopyA n_cpa; static ncCDA n_cda; static ncSFA n_sfa;

static HANDLE WINAPI nc_cfa(LPCSTR p, DWORD a, DWORD s, LPSECURITY_ATTRIBUTES sa, DWORD d, DWORD f, HANDLE t)
{
    char n[MAX_PATH * 2]; int ro = nc_readonly(a, d), ok = ro && nc_norm(p, n, sizeof n);
    if (ok) { DWORD e = nc_lookup(n); if (e) { SetLastError(e); return INVALID_HANDLE_VALUE; } }
    if (!ro) nc_touch("create/write", p);
    HANDLE r = n_cfa(p, a, s, sa, d, f, t);
    if (ok && r == INVALID_HANDLE_VALUE) { DWORD e = GetLastError(); nc_add(n, e); SetLastError(e); }
    return r;
}
static HANDLE WINAPI nc_cfw(LPCWSTR p, DWORD a, DWORD s, LPSECURITY_ATTRIBUTES sa, DWORD d, DWORD f, HANDLE t)
{
    char n[MAX_PATH * 2]; int ro = nc_readonly(a, d), ok = ro && nc_norm_w(p, n, sizeof n);
    if (ok) { DWORD e = nc_lookup(n); if (e) { SetLastError(e); return INVALID_HANDLE_VALUE; } }
    if (!ro) { char u[MAX_PATH * 2]; if (p && WideCharToMultiByte(CP_UTF8, 0, p, -1, u, sizeof u, NULL, NULL)) nc_touch("create/write", u); else nc_clear("create/write", "?"); }
    HANDLE r = n_cfw(p, a, s, sa, d, f, t);
    if (ok && r == INVALID_HANDLE_VALUE) { DWORD e = GetLastError(); nc_add(n, e); SetLastError(e); }
    return r;
}
static DWORD WINAPI nc_gfa(LPCSTR p)
{
    char n[MAX_PATH * 2]; int ok = nc_norm(p, n, sizeof n); InterlockedIncrement(&nc_attr_calls);
    if (ok) { DWORD e = nc_lookup(n); if (e) { SetLastError(e); return INVALID_FILE_ATTRIBUTES; } }
    DWORD r = n_gfa(p);
    if (ok && r == INVALID_FILE_ATTRIBUTES) { DWORD e = GetLastError(); nc_add(n, e); SetLastError(e); }
    return r;
}
static BOOL WINAPI nc_gfax(LPCSTR p, GET_FILEEX_INFO_LEVELS l, LPVOID o)
{
    char n[MAX_PATH * 2]; int ok = nc_norm(p, n, sizeof n); InterlockedIncrement(&nc_attr_calls);
    if (ok) { DWORD e = nc_lookup(n); if (e) { SetLastError(e); return FALSE; } }
    BOOL r = n_gfax(p, l, o);
    if (ok && !r) { DWORD e = GetLastError(); nc_add(n, e); SetLastError(e); }
    return r;
}
static HANDLE WINAPI nc_ffa(LPCSTR p, LPWIN32_FIND_DATAA d) { InterlockedIncrement(&nc_find_calls); return n_ffa(p, d); }
static BOOL WINAPI nc_dfa(LPCSTR p) { BOOL r = n_dfa(p); if (r) nc_touch("delete", p); return r; }
static BOOL WINAPI nc_rda(LPCSTR p) { BOOL r = n_rda(p); if (r) nc_touch("rmdir", p); return r; }
static BOOL WINAPI nc_mfa(LPCSTR a, LPCSTR b) { BOOL r = n_mfa(a, b); if (r) { nc_touch("move", a); nc_touch("move", b); } return r; }
static BOOL WINAPI nc_cpa(LPCSTR a, LPCSTR b, BOOL f) { BOOL r = n_cpa(a, b, f); if (r) nc_touch("copy", b); return r; }
/* only a folder that was really created can make a missing path exist */
static BOOL WINAPI nc_cda(LPCSTR p, LPSECURITY_ATTRIBUTES s) { BOOL r = n_cda(p, s); if (r) nc_touch("mkdir", p); return r; }
static BOOL WINAPI nc_sfa(LPCSTR p, DWORD a) { return n_sfa(p, a); }   /* attributes do not make files appear */

static int nc_iat(const char *dll, const char *fn, void *hook, void **orig)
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
static void negcache_install(void)
{
    /* game root = the folder above src\SYSTEM (exe folder's grandparent) */
    char exe[MAX_PATH]; DWORD k = GetModuleFileNameA(NULL, exe, sizeof exe);
    if (!k || k >= sizeof exe) { lg("negcache: no exe path, OFF"); return; }
    for (int up = 0; up < 3; up++) { char *s = strrchr(exe, '\\'); if (!s) { lg("negcache: short exe path, OFF"); return; } *s = 0; }
    for (char *c = exe; *c; c++) { if (*c >= 'A' && *c <= 'Z') *c += 32; if (*c == '/') *c = '\\'; }
    snprintf(nc_root, sizeof nc_root, "%s\\", exe); nc_rootlen = (int)strlen(nc_root);
    InitializeCriticalSection(&nc_cs);
    int ok = 0;
    ok += nc_iat("KERNEL32.dll", "CreateFileA", nc_cfa, (void **)&n_cfa);
    ok += nc_iat("KERNEL32.dll", "CreateFileW", nc_cfw, (void **)&n_cfw);
    ok += nc_iat("KERNEL32.dll", "GetFileAttributesA", nc_gfa, (void **)&n_gfa);
    ok += nc_iat("KERNEL32.dll", "GetFileAttributesExA", nc_gfax, (void **)&n_gfax);
    ok += nc_iat("KERNEL32.dll", "FindFirstFileA", nc_ffa, (void **)&n_ffa);
    ok += nc_iat("KERNEL32.dll", "DeleteFileA", nc_dfa, (void **)&n_dfa);
    ok += nc_iat("KERNEL32.dll", "RemoveDirectoryA", nc_rda, (void **)&n_rda);
    ok += nc_iat("KERNEL32.dll", "MoveFileA", nc_mfa, (void **)&n_mfa);
    ok += nc_iat("KERNEL32.dll", "CopyFileA", nc_cpa, (void **)&n_cpa);
    ok += nc_iat("KERNEL32.dll", "CreateDirectoryA", nc_cda, (void **)&n_cda);
    ok += nc_iat("KERNEL32.dll", "SetFileAttributesA", nc_sfa, (void **)&n_sfa);
    nc_on = n_cfa || n_cfw || n_gfa || n_gfax;
    lg("negcache: %s, %d of 11 imports hooked, game root %s", nc_on ? "ON" : "OFF", ok, nc_root);
}
static void negcache_stats(char *b, int n)
{
    snprintf(b, n, "negcache hits %ld, remembered %ld, clears %ld, full %ld, attr-queries %ld, findfirst %ld",
             nc_hits, nc_added, nc_clears, nc_full, nc_attr_calls, nc_find_calls);
}
