/* ---- root cause of the offline online-crashes: the online manager's
 * constructor (exe 0xb279e0) fills a pool of only 20 request objects
 * (loop counter "mov dword [ebp-10h], 14h" at 0xb27b15). Offline, requests
 * never complete and never return to the pool, so after ~31 min the
 * allocator (0xac47d0) returns NULL and whichever of its ~110 unchecked
 * callers runs next crashes (login state 0xabe09c, Briggs ConnectToServer
 * 0xa13588, ...). 2000 requests (~70 KB) last ~50 h of play. Runs from
 * DllMain, before the exe's own startup code builds the manager. */
static void patch_pool(void)
{
    static const BYTE want[7] = { 0xc7,0x45,0xf0, 0x14,0x00,0x00,0x00 };
    BYTE *at = (BYTE *)0xb27b15;
    MEMORY_BASIC_INFORMATION mb;
    if (!VirtualQuery(at, &mb, sizeof mb) || mb.State != MEM_COMMIT || memcmp(at, want, sizeof want)) {
        lg("pool patch: bytes differ, NOT applied"); return;
    }
    DWORD old; VirtualProtect(at, 7, PAGE_EXECUTE_READWRITE, &old);
    *(DWORD *)(at + 3) = 2000;
    VirtualProtect(at, 7, old, &old);
    FlushInstructionCache(GetCurrentProcess(), at, 7);
    lg("pool patch: applied (online request pool 20 -> 2000)");
}
