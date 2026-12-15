/* ---- dead-service gear unlocks (Uplay points, companion app, website).
 * exe 0x596770 is the loadout item availability check (item in eax):
 *   item[1] == 0 -> 0 "locked" (callers then build the lock reason at 0x58f100:
 *                   Locked_Uplay / Locked_Website / ...)
 *   item[0] == 0 -> 1 free;  else 3 if the name is in the owned list, 2 buyable.
 * The name is the FString at item+0x18 (char *, length at +0x1c).
 * We set item[1] = 1 for names on the list below before the check runs, so the
 * item becomes available (buyable with in-game money if it has a price).
 * Every distinct name the check sees is logged once with its flags, so a name
 * the list misses can be added from the log. */
static const char *const unlock_names[] = {
    "USP45", "G36C", "SMG_MP5", "MP510", "ACS12", "PP19", "PP18",
    "Raven", "Alpha", "Elite", "GlowsBlue", "LightPaleBlue",
    "SuitL", "SPHelmetSuitC", NULL
};
static unsigned unlock_seen_bits[4096 / 32];
static unsigned unlock_seen_count, unlock_applied_count;

static int unlock_match(const char *n)
{
    for (int i = 0; unlock_names[i]; i++)
        if (stristr_(n, unlock_names[i])) return 1;
    return 0;
}

static void __cdecl unlock_check(BYTE *item)
{
    if (!item) return;
    const char *name = *(const char **)(item + 0x18);
    int len = *(int *)(item + 0x1c);
    if (!name || len <= 0 || len > 256 || IsBadReadPtr(name, 1)) return;
    unsigned h = 2166136261u;
    for (const char *c = name; *c && c - name < 256; c++) h = (h ^ (BYTE)(*c | 32)) * 16777619u;
    h &= 4095;
    int first = !(unlock_seen_bits[h >> 5] & (1u << (h & 31)));
    /* Uplay rewards carry their reward id in the FString at +0x44 (the lock-reason code shows
     * Locked_Uplay for exactly those): unlock every one of them. */
    const char *uplay = *(const char **)(item + 0x44);
    int ulen = *(int *)(item + 0x48);
    if (!uplay || ulen <= 1 || ulen > 256 || IsBadReadPtr(uplay, 1) || !uplay[0]) uplay = NULL;
    int match = unlock_match(name) || uplay != NULL;
    if (first) {
        unlock_seen_bits[h >> 5] |= 1u << (h & 31);
        if (unlock_seen_count++ < 1500)
            lg("item t=%lu '%s' flags=%u,%u uplay='%s' p74=%d p78=%d%s", GetTickCount(), name, item[0], item[1],
               uplay ? uplay : "", *(int *)(item + 0x74), *(int *)(item + 0x78),
               match ? (item[1] ? " (target, already unlocked)" : " (target -> UNLOCKED)") : "");
    }
    if (match && !item[1]) {
        item[1] = 1;
        unlock_applied_count++;
    }
}

static void patch_unlock(void)
{
    static const BYTE want[8] = { 0x56, 0x8b, 0xf0, 0xa1, 0x4c, 0x05, 0x2d, 0x03 };
    BYTE *at = (BYTE *)0x596770, *cont = (BYTE *)0x596778;
    MEMORY_BASIC_INFORMATION mb;
    if (!VirtualQuery(at, &mb, sizeof mb) || mb.State != MEM_COMMIT || memcmp(at, want, sizeof want)) {
        lg("unlock patch: bytes differ, NOT applied"); return;
    }
    BYTE *s = VirtualAlloc(NULL, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE), *p = s;
    *p++ = 0x60;                                                 /* pushad */
    *p++ = 0x9c;                                                 /* pushfd */
    *p++ = 0x50;                                                 /* push eax (item) */
    *p++ = 0xe8; *(DWORD *)p = (DWORD)((BYTE *)unlock_check - (p + 4)); p += 4;  /* call unlock_check */
    *p++ = 0x83; *p++ = 0xc4; *p++ = 0x04;                       /* add esp,4 */
    *p++ = 0x9d;                                                 /* popfd */
    *p++ = 0x61;                                                 /* popad */
    memcpy(p, want, 8); p += 8;                                  /* original 8 bytes */
    *p++ = 0xe9; *(DWORD *)p = (DWORD)(cont - (p + 4)); p += 4;  /* jmp 0x596778 */
    DWORD old; VirtualProtect(at, 8, PAGE_EXECUTE_READWRITE, &old);
    at[0] = 0xe9; *(DWORD *)(at + 1) = (DWORD)(s - (at + 5));
    memset(at + 5, 0x90, 3);
    VirtualProtect(at, 8, old, &old);
    FlushInstructionCache(GetCurrentProcess(), at, 8);
    lg("unlock patch: applied (availability check 0x596770 hooked, %d name patterns)",
       (int)(sizeof unlock_names / sizeof unlock_names[0]) - 1);
}
