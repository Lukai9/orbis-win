/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* orbispad: orbis-win's own controller layer for DirectInput 8 games.
 *
 * dinput8.dll replacement that forwards everything to the system dinput8 and
 * adds ONE virtual game controller fed from XInput (on orbis-win XInput is the
 * PS4 pad). The virtual device's identity (name, VID/PID), axes, buttons, POV
 * and stick processing are configured per game in orbispad.ini next to the DLL,
 * so a game sees exactly the controller its own controller code expects.
 * Pad buttons can also be turned into keyboard keys (menus, quick save, ...).
 *
 * Test mode: Script=<file> in orbispad.ini (or ORBISPAD_SCRIPT) replays a pad
 * timeline instead of reading XInput; Log=1 writes orbispad.log.
 *
 * Clean-room: written from the public DirectInput 8 interface only. */
#define INITGUID
#define DIRECTINPUT_VERSION 0x0800
#include <windows.h>
#include <dinput.h>
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ config */

enum src {
    S_NONE, S_LX, S_LY, S_RX, S_RY, S_LT, S_RT, S_LXNEG, S_LYNEG, S_RXNEG, S_RYNEG,
    /* digital */
    S_A, S_B, S_X, S_Y, S_LB, S_RB, S_BACK, S_START, S_LS, S_RS, S_DUP, S_DDOWN, S_DLEFT, S_DRIGHT,
    S_LTD, S_RTD, S_GUIDE, S_COUNT
};
static const char *src_names[S_COUNT] = {
    "None", "LeftX", "LeftY", "RightX", "RightY", "LeftTrigger", "RightTrigger", "-LeftX", "-LeftY", "-RightX", "-RightY",
    "A", "B", "X", "Y", "LB", "RB", "Back", "Start", "LS", "RS", "DUp", "DDown", "DLeft", "DRight",
    "LT", "RT", "Guide"};

#define MAX_AXES 8
#define MAX_BUTTONS 32
#define MAX_KEYS 32
#define MAX_OBJS (MAX_AXES + 1 + MAX_BUTTONS)

enum { AX_X, AX_Y, AX_Z, AX_RX, AX_RY, AX_RZ, AX_S0, AX_S1, AX_TOTAL };
static const GUID *axis_guids[AX_TOTAL] = {&GUID_XAxis, &GUID_YAxis, &GUID_ZAxis, &GUID_RxAxis,
                                           &GUID_RyAxis, &GUID_RzAxis, &GUID_Slider, &GUID_Slider};
static const char *axis_keys[AX_TOTAL] = {"X", "Y", "Z", "RX", "RY", "RZ", "Slider0", "Slider1"};
static const WCHAR *axis_namesW[AX_TOTAL] = {L"X Axis", L"Y Axis", L"Z Axis", L"X Rotation", L"Y Rotation", L"Z Rotation", L"Slider", L"Slider"};
static const WORD axis_usage[AX_TOTAL] = {0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x36};

struct keymap { int src; int src2; WORD vk; int hold_ms; };

static struct config {
    WCHAR name[MAX_PATH];
    WORD vid, pid;
    DWORD devtype;
    int axis_src[AX_TOTAL];       /* S_NONE = axis absent */
    int trigger_rest_center;      /* trigger axes rest at the middle of the range (pressed = max) */
    int pov_dpad;                 /* 1 = report the d-pad as POV 0 */
    int nbuttons;
    int button_src[MAX_BUTTONS];
    double dead_l, dead_r, dead_t; /* radial dead zones (0..1), trigger threshold */
    double curve_l, curve_r;       /* response exponent after dead zone */
    double scale_l, scale_r;       /* output multiplier (clamped) */
    double outer;                  /* deflection treated as full (0..1) */
    double anti_l, anti_r;         /* per-axis anti dead zone: cancels a game-side DeadZone=x that rescales */
    int invert_ry, invert_rx;
    int nkeys;
    struct keymap keys[MAX_KEYS];
    int pad_index;                 /* -1 = first connected */
    int log;
    char script[MAX_PATH];
    char xinput[MAX_PATH];
    int hide_real;                 /* hide real game controllers from enumeration */
    int spy;                       /* wrap the game's keyboard/mouse devices (diagnostics) */
    int park_cursor;               /* move a stray mouse cursor off menu items when the pad navigates */
    /* [IdleKeys]: pad buttons that become keyboard keys only while the game is NOT reading
     * the pad (videos, cutscenes, logos: these games only skip on a real key there). */
    int nidle;
    struct keymap idle[MAX_KEYS];
    int idle_ms;                   /* no pad read for this long = the game is not reading the pad */
    int idle_hold;                 /* how long a skip key is held (ms) */
    int idle_set;                  /* [IdleKeys] present in the ini (else defaults) */
} cfg;

/* last time the game read the pad: our DirectInput device or its own XInputGetState calls */
static volatile DWORD g_last_poll;
static volatile LONG g_polls;
static void note_poll(void) { g_last_poll = GetTickCount(); InterlockedIncrement(&g_polls); }
static char b_ignore_cfg[256] = "\x01";   /* VideoIgnore from the ini ("\x01" = not set) */
static volatile LONG g_video_skippable;   /* open Bink videos that are not menu backgrounds */
static int pulse_btn = -1, pulse_count;   /* [General] ResumePulse */
static DWORD pulse_start;                 /* 0 = idle */
static void pulse_on_poll(void);

static char base_dir[MAX_PATH];
static FILE *g_logf;
static CRITICAL_SECTION lock;
static HMODULE self;

static void logmsg(const char *fmt, ...)
{
    if (!cfg.log) return;
    EnterCriticalSection(&lock);
    if (!g_logf) {
        char p[MAX_PATH];
        snprintf(p, sizeof(p), "%sorbispad.log", base_dir);
        g_logf = fopen(p, "w");
    }
    if (g_logf) {
        va_list a;
        fprintf(g_logf, "%8lu ", GetTickCount());
        va_start(a, fmt); vfprintf(g_logf, fmt, a); va_end(a);
        fputc('\n', g_logf); fflush(g_logf);
    }
    LeaveCriticalSection(&lock);
}

static int parse_src(const char *s)
{
    while (*s == ' ' || *s == '\t') s++;
    for (int i = 0; i < S_COUNT; i++)
        if (!_stricmp(s, src_names[i])) return i;
    return S_NONE;
}

static void trim(char *s)
{
    char *e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' || e[-1] == '\n')) *--e = 0;
    char *b = s; while (*b == ' ' || *b == '\t') b++;
    if (b != s) memmove(s, b, strlen(b) + 1);
}

static WORD parse_vk(const char *s)
{
    static const struct { const char *n; WORD vk; } names[] = {
        {"Esc", VK_ESCAPE}, {"Escape", VK_ESCAPE}, {"Enter", VK_RETURN}, {"Return", VK_RETURN}, {"Space", VK_SPACE},
        {"Tab", VK_TAB}, {"Backspace", VK_BACK}, {"Up", VK_UP}, {"Down", VK_DOWN}, {"Left", VK_LEFT}, {"Right", VK_RIGHT},
        {"Shift", VK_SHIFT}, {"Ctrl", VK_CONTROL}, {"Alt", VK_MENU}, {"PageUp", VK_PRIOR}, {"PageDown", VK_NEXT},
        {"Home", VK_HOME}, {"End", VK_END}, {"Insert", VK_INSERT}, {"Delete", VK_DELETE},
        {"F1", VK_F1}, {"F2", VK_F2}, {"F3", VK_F3}, {"F4", VK_F4}, {"F5", VK_F5}, {"F6", VK_F6}, {"F7", VK_F7},
        {"F8", VK_F8}, {"F9", VK_F9}, {"F10", VK_F10}, {"F11", VK_F11}, {"F12", VK_F12}};
    for (unsigned i = 0; i < sizeof(names) / sizeof(names[0]); i++)
        if (!_stricmp(s, names[i].n)) return names[i].vk;
    if (strlen(s) == 1 && isalnum((unsigned char)s[0])) return (WORD)toupper((unsigned char)s[0]);
    if (!_strnicmp(s, "0x", 2)) return (WORD)strtoul(s, NULL, 16);
    return 0;
}

static void config_defaults(void)
{
    memset(&cfg, 0, sizeof(cfg));
    lstrcpyW(cfg.name, L"Xbox Controller");
    cfg.vid = 0x045e; cfg.pid = 0x028e;
    cfg.devtype = DI8DEVTYPE_GAMEPAD | (DI8DEVTYPEGAMEPAD_STANDARD << 8) | DIDEVTYPE_HID;
    cfg.axis_src[AX_X] = S_LX; cfg.axis_src[AX_Y] = S_LY; cfg.axis_src[AX_Z] = S_RX; cfg.axis_src[AX_RZ] = S_RY;
    cfg.pov_dpad = 1;
    static const int def_buttons[] = {S_A, S_B, S_X, S_Y, S_LB, S_RB, S_LTD, S_RTD, S_BACK, S_START, S_LS, S_RS};
    cfg.nbuttons = sizeof(def_buttons) / sizeof(def_buttons[0]);
    memcpy(cfg.button_src, def_buttons, sizeof(def_buttons));
    cfg.dead_l = 0.20; cfg.dead_r = 0.20; cfg.dead_t = 0.12;
    cfg.curve_l = 1.0; cfg.curve_r = 1.0; cfg.scale_l = 1.0; cfg.scale_r = 1.0; cfg.outer = 0.95;
    cfg.pad_index = -1;
}

static void config_load(void)
{
    char path[MAX_PATH], line[512], section[64] = "";
    config_defaults();
    snprintf(path, sizeof(path), "%sorbispad.ini", base_dir);
    FILE *f = fopen(path, "r");
    if (f) {
        int buttons_set = 0, axes_set = 0;
        while (fgets(line, sizeof(line), f)) {
            char *c = strchr(line, ';'); if (c) *c = 0;
            trim(line);
            if (!line[0]) continue;
            if (line[0] == '[') { char *e = strchr(line, ']'); if (e) *e = 0; snprintf(section, sizeof(section), "%s", line + 1); continue; }
            char *eq = strchr(line, '='); if (!eq) continue;
            *eq = 0; char *k = line, *v = eq + 1; trim(k); trim(v);
            if (!_stricmp(section, "Device")) {
                if (!_stricmp(k, "Name")) MultiByteToWideChar(CP_UTF8, 0, v, -1, cfg.name, MAX_PATH);
                else if (!_stricmp(k, "VendorID")) cfg.vid = (WORD)strtoul(v, NULL, 0);
                else if (!_stricmp(k, "ProductID")) cfg.pid = (WORD)strtoul(v, NULL, 0);
                else if (!_stricmp(k, "Type")) {
                    if (!_stricmp(v, "Joystick")) cfg.devtype = DI8DEVTYPE_JOYSTICK | (DI8DEVTYPEJOYSTICK_STANDARD << 8) | DIDEVTYPE_HID;
                    else cfg.devtype = DI8DEVTYPE_GAMEPAD | (DI8DEVTYPEGAMEPAD_STANDARD << 8) | DIDEVTYPE_HID;
                } else if (!_stricmp(k, "TriggerRest")) cfg.trigger_rest_center = !_stricmp(v, "Center");
                else if (!_stricmp(k, "POV")) cfg.pov_dpad = !_stricmp(v, "DPad");
                else if (!_stricmp(k, "Buttons")) {
                    if (!buttons_set) { cfg.nbuttons = 0; buttons_set = 1; }
                    char *tok = strtok(v, ",");
                    while (tok && cfg.nbuttons < MAX_BUTTONS) { char t[64]; snprintf(t, sizeof(t), "%s", tok); trim(t); cfg.button_src[cfg.nbuttons++] = parse_src(t); tok = strtok(NULL, ","); }
                } else if (!_stricmp(k, "HideRealControllers")) cfg.hide_real = atoi(v);
                else {
                    for (int a = 0; a < AX_TOTAL; a++)
                        if (!_stricmp(k, axis_keys[a])) {
                            if (!axes_set) { for (int b = 0; b < AX_TOTAL; b++) cfg.axis_src[b] = S_NONE; axes_set = 1; }
                            cfg.axis_src[a] = parse_src(v);
                        }
                }
            } else if (!_stricmp(section, "Sticks")) {
                double d = atof(v);
                if (!_stricmp(k, "LeftDeadZone")) cfg.dead_l = d;
                else if (!_stricmp(k, "RightDeadZone")) cfg.dead_r = d;
                else if (!_stricmp(k, "TriggerThreshold")) cfg.dead_t = d;
                else if (!_stricmp(k, "LeftCurve")) cfg.curve_l = d;
                else if (!_stricmp(k, "RightCurve")) cfg.curve_r = d;
                else if (!_stricmp(k, "LeftScale")) cfg.scale_l = d;
                else if (!_stricmp(k, "RightScale")) cfg.scale_r = d;
                else if (!_stricmp(k, "OuterZone")) cfg.outer = d;
                else if (!_stricmp(k, "LeftAntiDeadZone")) cfg.anti_l = d;
                else if (!_stricmp(k, "RightAntiDeadZone")) cfg.anti_r = d;
                else if (!_stricmp(k, "InvertRightY")) cfg.invert_ry = atoi(v);
                else if (!_stricmp(k, "InvertRightX")) cfg.invert_rx = atoi(v);
            } else if (!_stricmp(section, "IdleKeys")) {
                /* <Source> = <Key> ; IdleMs=<ms> */
                cfg.idle_set = 1;
                if (!_stricmp(k, "IdleMs")) cfg.idle_ms = atoi(v);
                else if (!_stricmp(k, "HoldMs")) cfg.idle_hold = atoi(v);
                else if (!_stricmp(k, "VideoIgnore")) snprintf(b_ignore_cfg, sizeof(b_ignore_cfg), "%s", v);
                else if (cfg.nidle < MAX_KEYS) {
                    struct keymap *m = &cfg.idle[cfg.nidle];
                    m->src = parse_src(k); m->src2 = S_NONE; m->hold_ms = 0; m->vk = parse_vk(v);
                    if (m->src != S_NONE && m->vk) cfg.nidle++;
                }
            } else if (!_stricmp(section, "Keys")) {
                /* <Source>[+<Source>] = <Key>[,hold_ms] */
                if (cfg.nkeys < MAX_KEYS) {
                    struct keymap *m = &cfg.keys[cfg.nkeys];
                    char a[64]; snprintf(a, sizeof(a), "%s", k);
                    char *plus = strchr(a, '+');
                    m->src2 = S_NONE;
                    if (plus) { *plus = 0; m->src2 = parse_src(plus + 1); }
                    m->src = parse_src(a);
                    char *comma = strchr(v, ','); m->hold_ms = 0;
                    if (comma) { *comma = 0; m->hold_ms = atoi(comma + 1); }
                    trim(v); m->vk = parse_vk(v);
                    if (m->src != S_NONE && m->vk) cfg.nkeys++;
                }
            } else if (!_stricmp(section, "General")) {
                if (!_stricmp(k, "Log")) cfg.log = atoi(v);
                else if (!_stricmp(k, "Script")) snprintf(cfg.script, sizeof(cfg.script), "%s", v);
                else if (!_stricmp(k, "PadIndex")) cfg.pad_index = atoi(v);
                else if (!_stricmp(k, "ResumePulse")) { int b = 0, c = 6; sscanf(v, "%d,%d", &b, &c); if (b >= 1 && b <= MAX_BUTTONS) { pulse_btn = b - 1; pulse_count = c > 0 && c < 20 ? c : 6; } }
                else if (!_stricmp(k, "XInput")) snprintf(cfg.xinput, sizeof(cfg.xinput), "%s", v);
                else if (!_stricmp(k, "Spy")) cfg.spy = atoi(v);
                else if (!_stricmp(k, "ParkCursor")) cfg.park_cursor = atoi(v);
            }
        }
        fclose(f);
    }
    if (!cfg.idle_set) {
        /* default: Cross/A and Options/Start skip (Enter / Esc), the keys these games take */
        cfg.idle[0] = (struct keymap){S_A, S_NONE, VK_RETURN, 0};
        cfg.idle[1] = (struct keymap){S_START, S_NONE, VK_ESCAPE, 0};
        cfg.nidle = 2;
    }
    if (cfg.idle_ms <= 0) cfg.idle_ms = 400;
    if (cfg.idle_hold <= 0) cfg.idle_hold = 250;
    const char *e;
    if ((e = getenv("ORBISPAD_LOG")) && *e) cfg.log = atoi(e);
    if ((e = getenv("ORBISPAD_SCRIPT")) && *e) snprintf(cfg.script, sizeof(cfg.script), "%s", e);
    logmsg("orbispad config: name=%ls vid=%04x pid=%04x buttons=%d pov=%d trigrest=%s dz=%.2f/%.2f curve=%.2f/%.2f scale=%.2f/%.2f keys=%d script=%s",
           cfg.name, cfg.vid, cfg.pid, cfg.nbuttons, cfg.pov_dpad, cfg.trigger_rest_center ? "center" : "min",
           cfg.dead_l, cfg.dead_r, cfg.curve_l, cfg.curve_r, cfg.scale_l, cfg.scale_r, cfg.nkeys, cfg.script[0] ? cfg.script : "-");
}

/* ------------------------------------------------------------------ pad source */

typedef struct { WORD wButtons; BYTE bLeftTrigger, bRightTrigger; SHORT sThumbLX, sThumbLY, sThumbRX, sThumbRY; } XPAD;
typedef struct { DWORD dwPacketNumber; XPAD Gamepad; } XSTATE;
typedef DWORD(WINAPI *xget_fn)(DWORD, XSTATE *);
static xget_fn xget;

struct script_step { DWORD t; XPAD pad; };
static struct script_step *script; static int script_n; static DWORD script_t0;

static char script_path[MAX_PATH];
static FILETIME script_mtime;
static DWORD script_checked;

static void script_load(void)
{
    if (!cfg.script[0]) return;
    char *p = script_path;
    if (cfg.script[1] == ':' || cfg.script[0] == '\\') snprintf(p, MAX_PATH, "%s", cfg.script);
    else snprintf(p, MAX_PATH, "%s%s", base_dir, cfg.script);
    WIN32_FILE_ATTRIBUTE_DATA fa;
    if (GetFileAttributesExA(p, GetFileExInfoStandard, &fa)) script_mtime = fa.ftLastWriteTime;
    FILE *f = fopen(p, "r");
    if (!f) { logmsg("script %s not found", p); return; }
    char line[256]; int cap = 0;
    free(script); script = NULL; script_n = 0;
    while (fgets(line, sizeof(line), f)) {
        /* ms buttons(hex) lx ly rx ry lt rt */
        unsigned long t, b; int lx, ly, rx, ry, lt, rt;
        if (line[0] == '#') continue;
        if (sscanf(line, "%lu %lx %d %d %d %d %d %d", &t, &b, &lx, &ly, &rx, &ry, &lt, &rt) != 8) continue;
        if (script_n == cap) { cap = cap ? cap * 2 : 64; script = realloc(script, cap * sizeof(*script)); }
        struct script_step *s = &script[script_n++];
        s->t = t; s->pad.wButtons = (WORD)b; s->pad.sThumbLX = (SHORT)lx; s->pad.sThumbLY = (SHORT)ly;
        s->pad.sThumbRX = (SHORT)rx; s->pad.sThumbRY = (SHORT)ry; s->pad.bLeftTrigger = (BYTE)lt; s->pad.bRightTrigger = (BYTE)rt;
    }
    fclose(f);
    script_t0 = GetTickCount();
    logmsg("script %s: %d steps", p, script_n);
}

static void xinput_load(void)
{
    static const char *names[] = {"xinput1_3.dll", "xinput1_4.dll", "xinput9_1_0.dll", "xinput1_2.dll", "xinput1_1.dll"};
    HMODULE m = NULL;
    if (cfg.xinput[0]) m = LoadLibraryA(cfg.xinput);
    for (unsigned i = 0; !m && i < sizeof(names) / sizeof(names[0]); i++) m = LoadLibraryA(names[i]);
    if (m) xget = (xget_fn)GetProcAddress(m, "XInputGetState");
    char n[MAX_PATH] = "-"; if (m) GetModuleFileNameA(m, n, sizeof(n));
    logmsg("xinput %s getstate=%p", n, xget);
}

static int read_pad(XPAD *out)
{
    memset(out, 0, sizeof(*out));
    if (script_path[0] && GetTickCount() - script_checked > 100) {
        WIN32_FILE_ATTRIBUTE_DATA fa;
        script_checked = GetTickCount();
        if (GetFileAttributesExA(script_path, GetFileExInfoStandard, &fa) && CompareFileTime(&fa.ftLastWriteTime, &script_mtime)) {
            EnterCriticalSection(&lock); script_load(); LeaveCriticalSection(&lock);
        }
    }
    if (script_path[0]) {
        EnterCriticalSection(&lock);
        if (script_n) {
            DWORD t = GetTickCount() - script_t0; int i = 0;
            if (script[0].t <= t) {
                while (i + 1 < script_n && script[i + 1].t <= t) i++;
                *out = script[i].pad;
            }
        }
        LeaveCriticalSection(&lock);
        return 1;
    }
    if (!xget) return 0;
    XSTATE st;
    if (cfg.pad_index >= 0) {
        if (xget(cfg.pad_index, &st) != ERROR_SUCCESS) return 0;
        *out = st.Gamepad; return 1;
    }
    for (DWORD i = 0; i < 4; i++)
        if (xget(i, &st) == ERROR_SUCCESS) { *out = st.Gamepad; return 1; }
    return 0;
}

/* processed pad: sticks -1..1 (y down = +1, DirectInput convention), triggers 0..1, buttons */
struct pstate { double lx, ly, rx, ry, lt, rt; WORD btn; int ltd, rtd; };

static double anti(double v, double a)
{
    if (a <= 0 || v == 0) return v;
    double m = a + fabs(v) * (1.0 - a);
    return v < 0 ? -m : m;
}

static void process_stick(double x, double y, double dz, double curve, double scale, double *ox, double *oy)
{
    double m = sqrt(x * x + y * y);
    if (m <= dz || m < 1e-6) { *ox = *oy = 0; return; }
    double outer = cfg.outer > dz + 0.05 ? cfg.outer : 1.0;
    double n = (m - dz) / (outer - dz); if (n > 1) n = 1;
    n = pow(n, curve > 0.1 ? curve : 1.0) * scale; if (n > 1) n = 1;
    double ux = x / m, uy = y / m;
    /* map the circle onto the square so a full diagonal gives full deflection on both axes
     * (DirectInput games expect square joystick travel) */
    double ax = fabs(ux), ay = fabs(uy), mx = ax > ay ? ax : ay;
    double k = mx > 1e-6 ? 1.0 / mx : 1.0;
    double sx = ux * k * n, sy = uy * k * n;
    *ox = sx > 1 ? 1 : sx < -1 ? -1 : sx;
    *oy = sy > 1 ? 1 : sy < -1 ? -1 : sy;
}

static void get_pstate(struct pstate *p)
{
    XPAD x; memset(p, 0, sizeof(*p));
    if (!read_pad(&x)) return;
    double lx = x.sThumbLX / 32767.0, ly = -x.sThumbLY / 32767.0, rx = x.sThumbRX / 32767.0, ry = -x.sThumbRY / 32767.0;
    process_stick(lx, ly, cfg.dead_l, cfg.curve_l, cfg.scale_l, &p->lx, &p->ly);
    process_stick(rx, ry, cfg.dead_r, cfg.curve_r, cfg.scale_r, &p->rx, &p->ry);
    p->lx = anti(p->lx, cfg.anti_l); p->ly = anti(p->ly, cfg.anti_l);
    p->rx = anti(p->rx, cfg.anti_r); p->ry = anti(p->ry, cfg.anti_r);
    if (cfg.invert_ry) p->ry = -p->ry;
    if (cfg.invert_rx) p->rx = -p->rx;
    p->lt = x.bLeftTrigger / 255.0; p->rt = x.bRightTrigger / 255.0;
    if (p->lt < cfg.dead_t) p->lt = 0;
    if (p->rt < cfg.dead_t) p->rt = 0;
    double th = cfg.dead_t > 0.3 ? cfg.dead_t : 0.3;
    p->ltd = x.bLeftTrigger > 255 * th;
    p->rtd = x.bRightTrigger > 255 * th;
    p->btn = x.wButtons;
}

static int src_digital(const struct pstate *p, int s)
{
    switch (s) {
    case S_A: return !!(p->btn & 0x1000); case S_B: return !!(p->btn & 0x2000);
    case S_X: return !!(p->btn & 0x4000); case S_Y: return !!(p->btn & 0x8000);
    case S_LB: return !!(p->btn & 0x0100); case S_RB: return !!(p->btn & 0x0200);
    case S_BACK: return !!(p->btn & 0x0020); case S_START: return !!(p->btn & 0x0010);
    case S_LS: return !!(p->btn & 0x0040); case S_RS: return !!(p->btn & 0x0080);
    case S_DUP: return !!(p->btn & 0x0001); case S_DDOWN: return !!(p->btn & 0x0002);
    case S_DLEFT: return !!(p->btn & 0x0004); case S_DRIGHT: return !!(p->btn & 0x0008);
    case S_GUIDE: return !!(p->btn & 0x0400);
    case S_LTD: case S_LT: return p->ltd;
    case S_RTD: case S_RT: return p->rtd;
    case S_LX: return p->lx > 0.5; case S_LXNEG: return p->lx < -0.5;
    case S_LY: return p->ly > 0.5; case S_LYNEG: return p->ly < -0.5;
    case S_RX: return p->rx > 0.5; case S_RXNEG: return p->rx < -0.5;
    case S_RY: return p->ry > 0.5; case S_RYNEG: return p->ry < -0.5;
    }
    return 0;
}

/* axis value in -1..1 (sticks) or 0..1 (triggers, flag set) */
static double src_axis(const struct pstate *p, int s, int *is_trigger)
{
    *is_trigger = 0;
    switch (s) {
    case S_LX: return p->lx; case S_LY: return p->ly; case S_RX: return p->rx; case S_RY: return p->ry;
    case S_LXNEG: return -p->lx; case S_LYNEG: return -p->ly; case S_RXNEG: return -p->rx; case S_RYNEG: return -p->ry;
    case S_LT: *is_trigger = 1; return p->lt; case S_RT: *is_trigger = 1; return p->rt;
    }
    if (s > S_RYNEG) { *is_trigger = 1; return src_digital(p, s) ? 1.0 : 0.0; }
    return 0;
}

/* ------------------------------------------------------------------ keyboard actions */

static void send_key(WORD vk, int down)
{
    INPUT in; memset(&in, 0, sizeof(in));
    in.type = INPUT_KEYBOARD; in.ki.wVk = vk;
    in.ki.wScan = (WORD)MapVirtualKeyA(vk, MAPVK_VK_TO_VSC);
    in.ki.dwFlags = down ? 0 : KEYEVENTF_KEYUP;
    if (vk == VK_UP || vk == VK_DOWN || vk == VK_LEFT || vk == VK_RIGHT || vk == VK_PRIOR || vk == VK_NEXT ||
        vk == VK_HOME || vk == VK_END || vk == VK_INSERT || vk == VK_DELETE) in.ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
    SendInput(1, &in, sizeof(in));
}

static int key_down_state[MAX_KEYS];
static DWORD key_since[MAX_KEYS];

/* combos win over their single-button parts: a single mapping is suppressed while a
 * combo that contains its button is held */
/* Modifiers: the first button of a [Keys] combo (Back in Back+X). The game never sees a
 * modifier while it is held; released without a combo it is reported as a short tap. While
 * a combo is held its second button is hidden from the game too, until that button is let go. */
static int is_modifier[S_COUNT];
static volatile LONG g_suppress;            /* bit per source: hidden from the game */
static volatile DWORD g_tap_until[S_COUNT]; /* modifier tap: reported pressed until this tick */
static void modifiers_init(void)
{
    for (int i = 0; i < cfg.nkeys; i++)
        if (cfg.keys[i].src2 != S_NONE && cfg.keys[i].src < 32) is_modifier[cfg.keys[i].src] = 1;
}
static void modifiers_update(const struct pstate *p)
{
    static int was[S_COUNT], used[S_COUNT]; static LONG latched;
    DWORD now = GetTickCount(); LONG sup = 0, held = 0;
    for (int s = 0; s < S_COUNT && s < 32; s++) if (src_digital(p, s)) held |= 1L << s;
    for (int s = 0; s < S_COUNT && s < 32; s++) {
        if (!is_modifier[s]) continue;
        int down = !!(held & (1L << s));
        if (down) {
            for (int j = 0; j < cfg.nkeys; j++)
                if (cfg.keys[j].src == s && cfg.keys[j].src2 != S_NONE && (held & (1L << cfg.keys[j].src2))) { used[s] = 1; sup |= 1L << cfg.keys[j].src2; }
        } else if (was[s]) {
            if (!used[s]) { g_tap_until[s] = (now + 200) ? now + 200 : 1; logmsg("modifier %s tap", src_names[s]); }
            used[s] = 0;
        }
        was[s] = down;
    }
    latched = (latched | sup) & held;
    g_suppress = latched;
}
static int btn_for_game(const struct pstate *p, int s)
{
    if (s < 32 && is_modifier[s]) return (LONG)(GetTickCount() - g_tap_until[s]) < 0;
    if (s < 32 && (g_suppress & (1L << s))) return 0;
    for (int j = 0; j < cfg.nkeys; j++)   /* modifier already down: hide the partner at once */
        if (cfg.keys[j].src2 == s && cfg.keys[j].src < 32 && is_modifier[cfg.keys[j].src] && src_digital(p, cfg.keys[j].src)) return 0;
    return src_digital(p, s);
}

static void keys_update(const struct pstate *p)
{
    int want[MAX_KEYS];
    modifiers_update(p);
    for (int i = 0; i < cfg.nkeys; i++) {
        struct keymap *m = &cfg.keys[i];
        want[i] = src_digital(p, m->src) && (m->src2 == S_NONE || src_digital(p, m->src2));
        /* a single mapping of a combo partner stays off until that button is released */
        if (m->src2 == S_NONE && m->src < 32 && (g_suppress & (1L << m->src))) want[i] = 0;
        if (m->src2 == S_NONE && m->src < 32 && is_modifier[m->src]) want[i] = 0;
    }
    for (int i = 0; i < cfg.nkeys; i++) {
        if (!want[i] || cfg.keys[i].src2 != S_NONE) continue;
        for (int j = 0; j < cfg.nkeys; j++)
            if (want[j] && cfg.keys[j].src2 != S_NONE && (cfg.keys[j].src == cfg.keys[i].src || cfg.keys[j].src2 == cfg.keys[i].src)) want[i] = 0;
    }
    DWORD now = GetTickCount();
    for (int i = 0; i < cfg.nkeys; i++) {
        struct keymap *m = &cfg.keys[i];
        if (want[i] && !key_down_state[i]) {
            if (!key_since[i]) key_since[i] = now ? now : 1;
            if (now - key_since[i] >= (DWORD)m->hold_ms) { key_down_state[i] = 1; send_key(m->vk, 1); logmsg("key %02x down", m->vk); }
        } else if (!want[i]) {
            key_since[i] = 0;
            if (key_down_state[i]) { key_down_state[i] = 0; send_key(m->vk, 0); logmsg("key %02x up", m->vk); }
        }
    }
}

volatile LONG spy_mouse_acquired, spy_mouse_reads, spy_kbd_acquired;
static void u_report(void);
/* Menus that follow the mouse let a cursor resting on an item override stick navigation.
 * When the pad starts navigating and the cursor is inside our window but not parked at the
 * window centre (where games keep it during mouse-look), move it to the left edge. */
static void park_cursor_update(const struct pstate *p)
{
    static int was_nav;
    int nav = fabs(p->lx) > 0.5 || fabs(p->ly) > 0.5 || (p->btn & 0x000f) || (p->btn & 0x1000);
    if (nav && !was_nav) {
        HWND w = GetForegroundWindow(); DWORD pid = 0;
        if (w) GetWindowThreadProcessId(w, &pid);
        if (pid == GetCurrentProcessId()) {
            RECT rc; POINT tl = {0, 0}, c;
            if (GetClientRect(w, &rc) && ClientToScreen(w, &tl) && GetCursorPos(&c)) {
                int cx = tl.x + rc.right / 2, cy = tl.y + rc.bottom / 2;
                int inside = c.x >= tl.x && c.x < tl.x + rc.right && c.y >= tl.y && c.y < tl.y + rc.bottom;
                int centred = abs(c.x - cx) <= 8 && abs(c.y - cy) <= 8;
                int parked = c.x <= tl.x + 3 && abs(c.y - cy) <= 3;
                if (inside && !centred && !parked) { SetCursorPos(tl.x + 2, cy); logmsg("parked cursor (was %ld,%ld)", c.x, c.y); }
            }
        }
    }
    was_nav = nav;
}

/* Videos/cutscenes: the game stops reading the pad and only a real key skips. While no
 * pad read has happened for idle_ms, a press of an [IdleKeys] button taps its key (down,
 * held ~3 frames, up). A button that [Keys] already maps is left to [Keys]. */
static void idle_keys_update(const struct pstate *p)
{
    static int was[MAX_KEYS], idle_prev = -1;
    static WORD up_vk[MAX_KEYS]; static DWORD up_at[MAX_KEYS];
    DWORD now = GetTickCount();
    /* before the game has read the pad once it is still starting up (console, launcher
     * windows): no keys then unless a video is open; and only into the game's own window */
    int unread = g_polls > 0 && now - g_last_poll > (DWORD)cfg.idle_ms;
    int idle = unread || g_video_skippable > 0;
    if (idle) {
        HWND fg = GetForegroundWindow(); DWORD pid = 0;
        if (fg) GetWindowThreadProcessId(fg, &pid);
        if (pid != GetCurrentProcessId()) idle = 0;
    }
    if (idle != idle_prev) { logmsg("skip keys %s (pad %s, videos %ld, polls=%ld)", idle ? "ON" : "off", unread ? "unread" : "read", g_video_skippable, g_polls); idle_prev = idle; }
    for (int i = 0; i < cfg.nidle; i++) {
        struct keymap *m = &cfg.idle[i];
        int down = src_digital(p, m->src);
        if (up_vk[i] && now - up_at[i] < 0x80000000u) { send_key(up_vk[i], 0); up_vk[i] = 0; }
        if (down && !was[i] && idle) {
            int mapped = 0;
            for (int j = 0; j < cfg.nkeys; j++) if (cfg.keys[j].src == m->src && cfg.keys[j].src2 == S_NONE) mapped = 1;
            if (!mapped) { send_key(m->vk, 1); up_vk[i] = m->vk; up_at[i] = now + cfg.idle_hold; logmsg("idle key %02x (pad not read for %lu ms)", m->vk, g_polls ? now - g_last_poll : 0); }
        }
        was[i] = down;
    }
}

static HANDLE key_thread;
static volatile LONG key_thread_stop;
static void xinput_iat_patch_all(void);
static DWORD WINAPI key_thread_proc(void *arg)
{
    (void)arg;
    DWORD started = GetTickCount(), patched = started;
    while (!key_thread_stop) {
        /* modules the engine loads later (the render device plays the videos) */
        if (GetTickCount() - patched > 2000 && GetTickCount() - started < 180000) { patched = GetTickCount(); xinput_iat_patch_all(); }
        struct pstate p; get_pstate(&p);
        keys_update(&p);
        if (cfg.nidle) idle_keys_update(&p);
        if (cfg.park_cursor) park_cursor_update(&p);
        Sleep(8);
    }
    return 0;
}

/* ------------------------------------------------------------------ device objects */

#define OBJ_AXIS 0
#define OBJ_POV 1
#define OBJ_BUTTON 2
struct dobj { int kind, index, axis; DWORD type; DWORD defofs; const GUID *guid; WCHAR name[32]; WORD usage, page; };
static struct dobj objs[MAX_OBJS];
static int nobjs, naxes, nbuttons_obj, npovs;

static void build_objects(void)
{
    nobjs = naxes = nbuttons_obj = npovs = 0;
    for (int a = 0; a < AX_TOTAL; a++) {
        if (cfg.axis_src[a] == S_NONE) continue;
        struct dobj *o = &objs[nobjs++];
        o->kind = OBJ_AXIS; o->index = naxes; o->axis = a; o->guid = axis_guids[a];
        o->type = DIDFT_ABSAXIS | DIDFT_MAKEINSTANCE(naxes);
        o->defofs = a < AX_S0 ? (DWORD)(a * 4) : (DWORD)(24 + (a - AX_S0) * 4);
        lstrcpyW(o->name, axis_namesW[a]); o->page = 1; o->usage = axis_usage[a];
        naxes++;
    }
    if (cfg.pov_dpad) {
        struct dobj *o = &objs[nobjs++];
        o->kind = OBJ_POV; o->index = 0; o->guid = &GUID_POV;
        o->type = DIDFT_POV | DIDFT_MAKEINSTANCE(0); o->defofs = 32;
        lstrcpyW(o->name, L"Hat Switch"); o->page = 1; o->usage = 0x39; npovs = 1;
    }
    for (int b = 0; b < cfg.nbuttons; b++) {
        struct dobj *o = &objs[nobjs++];
        o->kind = OBJ_BUTTON; o->index = b; o->guid = &GUID_Button;
        o->type = DIDFT_PSHBUTTON | DIDFT_MAKEINSTANCE(b); o->defofs = 48 + b;
        wsprintfW(o->name, L"Button %d", b); o->page = 9; o->usage = (WORD)(b + 1);
        nbuttons_obj++;
    }
}

/* ------------------------------------------------------------------ the device */

static const GUID PAD_INSTANCE = {0x6f726269, 0x7370, 0x6164, {0x8a, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01}};
static GUID pad_product(void)
{
    GUID g = {0, 0, 0, {0, 0, 'P', 'I', 'D', 'V', 'I', 'D'}};
    g.Data1 = MAKELONG(cfg.vid, cfg.pid);
    return g;
}

struct fmt_entry { int obj; DWORD ofs; };
struct pad_dev {
    const void *vtbl;
    LONG ref;
    int wide;
    int acquired;
    DWORD state_size;
    int nfmt;
    struct fmt_entry fmt[MAX_OBJS];
    DWORD pov_unmapped[4]; int npov_unmapped;
    LONG range_min[MAX_OBJS], range_max[MAX_OBJS];
    DWORD deadzone[MAX_OBJS], saturation[MAX_OBJS];
    DWORD buffer_size;
    DIDEVICEOBJECTDATA *buf; DWORD buf_n, buf_head; DWORD seq;
    LONG last_val[MAX_OBJS]; int have_last;
    HANDLE event;
    DWORD calls_state;
};

/* [General] ResumePulse=<button 1..32>,<count>: when the game starts reading the pad again
 * after a pause (level loaded, cutscene over), tap that virtual button <count> times.
 * Pandora Tomorrow: a hidden button bound to ZoomIn (= IncSpeed) pins the walk-speed step
 * at its maximum so the stick alone sets the speed. */
/* (pulse_btn, pulse_count, pulse_start declared at the top) */
static int pulse_active(int index)
{
    if (index != pulse_btn || !pulse_start) return 0;
    DWORD t = GetTickCount() - pulse_start;
    if (t >= (DWORD)pulse_count * 200u) { pulse_start = 0; return 0; }
    return (t % 200u) < 100u;
}
static void pulse_on_poll(void)
{
    static DWORD last;
    DWORD now = GetTickCount();
    if (pulse_btn >= 0 && (!last || now - last > 1500)) { pulse_start = (now + 700) ? now + 700 : 1; logmsg("resume pulse: button %d x%d", pulse_btn + 1, pulse_count); }
    last = now;
}

static LONG obj_value(struct pad_dev *d, int oi, const struct pstate *p)
{
    struct dobj *o = &objs[oi];
    if (o->kind == OBJ_BUTTON) {
        if (pulse_start && (LONG)(GetTickCount() - pulse_start) >= 0 && pulse_active(o->index)) return 0x80;
        return btn_for_game(p, cfg.button_src[o->index]) ? 0x80 : 0;
    }
    if (o->kind == OBJ_POV) {
        int u = btn_for_game(p, S_DUP), dn = btn_for_game(p, S_DDOWN), l = btn_for_game(p, S_DLEFT), r = btn_for_game(p, S_DRIGHT);
        int dx = r - l, dy = u - dn;
        if (!dx && !dy) return (LONG)0xffffffff;
        if (dx == 0) return dy > 0 ? 0 : 18000;
        if (dy == 0) return dx > 0 ? 9000 : 27000;
        if (dx > 0) return dy > 0 ? 4500 : 13500;
        return dy > 0 ? 31500 : 22500;
    }
    int trig;
    double v = src_axis(p, cfg.axis_src[o->axis], &trig);
    /* application dead zone / saturation (0..10000 of the deflection) */
    double dz = d->deadzone[oi] / 10000.0, sat = d->saturation[oi] / 10000.0;
    if (sat <= dz) sat = 1.0;
    if (!trig && (dz > 0 || sat < 1.0)) {
        double m = fabs(v);
        m = m <= dz ? 0 : (m - dz) / (sat - dz); if (m > 1) m = 1;
        v = v < 0 ? -m : m;
    }
    LONG lo = d->range_min[oi], hi = d->range_max[oi];
    double mid = (lo + (double)hi) / 2.0, half = (hi - (double)lo) / 2.0;
    double out;
    if (trig) out = cfg.trigger_rest_center ? mid + v * half : lo + v * (hi - (double)lo);
    else out = mid + v * half;
    if (out < lo) out = lo;
    if (out > hi) out = hi;
    return (LONG)floor(out + 0.5);
}

static void fill_state(struct pad_dev *d, const struct pstate *p, LONG *vals)
{
    for (int i = 0; i < nobjs; i++) vals[i] = obj_value(d, i, p);
}

static void write_state(struct pad_dev *d, const LONG *vals, BYTE *out, DWORD size)
{
    memset(out, 0, size);
    for (int i = 0; i < d->npov_unmapped; i++)
        if (d->pov_unmapped[i] + 4 <= size) memset(out + d->pov_unmapped[i], 0xff, 4);
    for (int i = 0; i < d->nfmt; i++) {
        struct fmt_entry *e = &d->fmt[i];
        struct dobj *o = &objs[e->obj];
        if (o->kind == OBJ_BUTTON) { if (e->ofs < size) out[e->ofs] = (BYTE)vals[e->obj]; }
        else if (e->ofs + 4 <= size) memcpy(out + e->ofs, &vals[e->obj], 4);
    }
}

static void set_default_format(struct pad_dev *d)
{
    d->nfmt = 0; d->state_size = sizeof(DIJOYSTATE2); d->npov_unmapped = 0;
    for (int i = 0; i < nobjs; i++) { d->fmt[d->nfmt].obj = i; d->fmt[d->nfmt].ofs = objs[i].defofs; d->nfmt++; }
}

static void buf_push(struct pad_dev *d, DWORD ofs, DWORD data)
{
    if (!d->buf || !d->buffer_size) return;
    if (d->buf_n == d->buffer_size) { d->buf_head = (d->buf_head + 1) % d->buffer_size; d->buf_n--; }
    DWORD idx = (d->buf_head + d->buf_n) % d->buffer_size;
    d->buf[idx].dwOfs = ofs; d->buf[idx].dwData = data; d->buf[idx].dwTimeStamp = GetTickCount();
    d->buf[idx].dwSequence = ++d->seq; d->buf[idx].uAppData = 0;
    d->buf_n++;
}

static void update_buffer(struct pad_dev *d)
{
    struct pstate p; LONG vals[MAX_OBJS];
    get_pstate(&p); fill_state(d, &p, vals);
    if (!d->have_last) { memcpy(d->last_val, vals, sizeof(vals)); d->have_last = 1; return; }
    for (int i = 0; i < d->nfmt; i++) {
        int oi = d->fmt[i].obj;
        if (vals[oi] != d->last_val[oi]) buf_push(d, d->fmt[i].ofs, (DWORD)vals[oi]);
    }
    memcpy(d->last_val, vals, sizeof(vals));
}

static int find_obj(DWORD what, DWORD how, struct pad_dev *d)
{
    if (how == DIPH_DEVICE) return -2;
    if (how == DIPH_BYOFFSET) {
        for (int i = 0; i < d->nfmt; i++) if (d->fmt[i].ofs == what) return d->fmt[i].obj;
        return -1;
    }
    if (how == DIPH_BYID) {
        for (int i = 0; i < nobjs; i++)
            if (DIDFT_GETINSTANCE(objs[i].type) == DIDFT_GETINSTANCE(what) && (DIDFT_GETTYPE(objs[i].type) & DIDFT_GETTYPE(what) & 0xff)) return i;
        return -1;
    }
    if (how == DIPH_BYUSAGE) {
        WORD page = HIWORD(what), usage = LOWORD(what);
        for (int i = 0; i < nobjs; i++) if (objs[i].page == page && objs[i].usage == usage) return i;
    }
    return -1;
}

/* the IDirectInputDevice8 methods (W layout; A differs only in string structs) */
#define DEV(This) ((struct pad_dev *)(This))

static HRESULT WINAPI d_QueryInterface(void *This, REFIID iid, void **out)
{
    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IDirectInputDevice8W) || IsEqualGUID(iid, &IID_IDirectInputDevice8A) ||
        IsEqualGUID(iid, &IID_IDirectInputDevice2W) || IsEqualGUID(iid, &IID_IDirectInputDevice2A) ||
        IsEqualGUID(iid, &IID_IDirectInputDevice7W) || IsEqualGUID(iid, &IID_IDirectInputDeviceW) ||
        IsEqualGUID(iid, &IID_IDirectInputDeviceA) || IsEqualGUID(iid, &IID_IDirectInputDevice7A)) {
        InterlockedIncrement(&DEV(This)->ref); *out = This; return S_OK;
    }
    *out = NULL; return E_NOINTERFACE;
}
static ULONG WINAPI d_AddRef(void *This) { return InterlockedIncrement(&DEV(This)->ref); }
static ULONG WINAPI d_Release(void *This)
{
    struct pad_dev *d = DEV(This); LONG r = InterlockedDecrement(&d->ref);
    if (!r) { logmsg("device released"); free(d->buf); HeapFree(GetProcessHeap(), 0, d); }
    return r;
}
static HRESULT WINAPI d_GetCapabilities(void *This, LPDIDEVCAPS caps)
{
    (void)This;
    if (!caps || (caps->dwSize != sizeof(DIDEVCAPS) && caps->dwSize != sizeof(DIDEVCAPS_DX3))) return DIERR_INVALIDPARAM;
    DWORD sz = caps->dwSize; memset(caps, 0, sz); caps->dwSize = sz;
    caps->dwFlags = DIDC_ATTACHED; caps->dwDevType = cfg.devtype;
    caps->dwAxes = naxes; caps->dwButtons = nbuttons_obj; caps->dwPOVs = npovs;
    if (sz == sizeof(DIDEVCAPS)) { caps->dwFirmwareRevision = 1; caps->dwHardwareRevision = 1; }
    logmsg("GetCapabilities axes=%d buttons=%d povs=%d", naxes, nbuttons_obj, npovs);
    return DI_OK;
}

static void fill_objinst(struct pad_dev *d, int i, DIDEVICEOBJECTINSTANCEW *w, DWORD size)
{
    memset(w, 0, size); w->dwSize = size;
    w->guidType = *objs[i].guid;
    w->dwOfs = objs[i].defofs;
    for (int k = 0; k < d->nfmt; k++) if (d->fmt[k].obj == i) { w->dwOfs = d->fmt[k].ofs; break; }
    w->dwType = objs[i].type;
    w->dwFlags = objs[i].kind == OBJ_AXIS ? DIDOI_ASPECTPOSITION : 0;
    lstrcpynW(w->tszName, objs[i].name, MAX_PATH);
    if (size >= sizeof(DIDEVICEOBJECTINSTANCEW)) { w->wUsagePage = objs[i].page; w->wUsage = objs[i].usage; }
}
static void objinst_w2a(const DIDEVICEOBJECTINSTANCEW *w, DIDEVICEOBJECTINSTANCEA *a, DWORD size)
{
    memset(a, 0, size); a->dwSize = size;
    a->guidType = w->guidType; a->dwOfs = w->dwOfs; a->dwType = w->dwType; a->dwFlags = w->dwFlags;
    WideCharToMultiByte(CP_ACP, 0, w->tszName, -1, a->tszName, MAX_PATH, NULL, NULL);
    if (size >= sizeof(DIDEVICEOBJECTINSTANCEA)) { a->wUsagePage = w->wUsagePage; a->wUsage = w->wUsage; }
}

static int obj_matches_flags(int i, DWORD flags)
{
    if (flags == DIDFT_ALL) return 1;
    if ((flags & DIDFT_AXIS) && objs[i].kind == OBJ_AXIS) return 1;
    if ((flags & DIDFT_BUTTON) && objs[i].kind == OBJ_BUTTON) return 1;
    if ((flags & DIDFT_POV) && objs[i].kind == OBJ_POV) return 1;
    return 0;
}

static HRESULT enum_objects(void *This, void *cb, void *ref, DWORD flags, int wide)
{
    struct pad_dev *d = DEV(This);
    logmsg("EnumObjects flags=%08lx wide=%d", flags, wide);
    if (!cb) return DIERR_INVALIDPARAM;
    for (int i = 0; i < nobjs; i++) {
        if (!obj_matches_flags(i, flags)) continue;
        DIDEVICEOBJECTINSTANCEW w; fill_objinst(d, i, &w, sizeof(w));
        BOOL r;
        if (wide) r = ((LPDIENUMDEVICEOBJECTSCALLBACKW)cb)(&w, ref);
        else { DIDEVICEOBJECTINSTANCEA a; objinst_w2a(&w, &a, sizeof(a)); r = ((LPDIENUMDEVICEOBJECTSCALLBACKA)cb)(&a, ref); }
        if (r == DIENUM_STOP) break;
    }
    return DI_OK;
}
static HRESULT WINAPI d_EnumObjectsW(void *This, LPDIENUMDEVICEOBJECTSCALLBACKW cb, LPVOID ref, DWORD flags) { return enum_objects(This, (void *)cb, ref, flags, 1); }
static HRESULT WINAPI d_EnumObjectsA(void *This, LPDIENUMDEVICEOBJECTSCALLBACKA cb, LPVOID ref, DWORD flags) { return enum_objects(This, (void *)cb, ref, flags, 0); }

#define PID(p) ((ULONG_PTR)(p))
static HRESULT WINAPI d_GetProperty(void *This, REFGUID prop, LPDIPROPHEADER h)
{
    struct pad_dev *d = DEV(This);
    ULONG_PTR id = (ULONG_PTR)prop;
    if (!h) return DIERR_INVALIDPARAM;
    if (id > 0xffff) return DIERR_UNSUPPORTED;
    int oi = find_obj(h->dwObj, h->dwHow, d);
    logmsg("GetProperty %lu obj=%lx how=%lu -> %d", (unsigned long)id, h->dwObj, h->dwHow, oi);
    if (id == PID(DIPROP_RANGE)) {
        LPDIPROPRANGE r = (LPDIPROPRANGE)h; int i = oi;
        if (oi == -1) return DIERR_OBJECTNOTFOUND;
        if (oi == -2) { for (i = 0; i < nobjs && objs[i].kind != OBJ_AXIS; i++); if (i == nobjs) return DIERR_UNSUPPORTED; }
        if (objs[i].kind != OBJ_AXIS) return DIERR_UNSUPPORTED;
        r->lMin = d->range_min[i]; r->lMax = d->range_max[i]; return DI_OK;
    }
    if (id == PID(DIPROP_DEADZONE) || id == PID(DIPROP_SATURATION)) {
        LPDIPROPDWORD p = (LPDIPROPDWORD)h; int i = oi;
        if (oi == -1) return DIERR_OBJECTNOTFOUND;
        if (oi == -2) for (i = 0; i < nobjs && objs[i].kind != OBJ_AXIS; i++);
        if (i >= nobjs) return DIERR_UNSUPPORTED;
        p->dwData = id == PID(DIPROP_DEADZONE) ? d->deadzone[i] : d->saturation[i]; return DI_OK;
    }
    if (id == PID(DIPROP_BUFFERSIZE)) { ((LPDIPROPDWORD)h)->dwData = d->buffer_size; return DI_OK; }
    if (id == PID(DIPROP_AXISMODE)) { ((LPDIPROPDWORD)h)->dwData = DIPROPAXISMODE_ABS; return DI_OK; }
    if (id == PID(DIPROP_GRANULARITY)) { ((LPDIPROPDWORD)h)->dwData = 1; return DI_OK; }
    if (id == PID(DIPROP_CALIBRATIONMODE)) { ((LPDIPROPDWORD)h)->dwData = DIPROPCALIBRATIONMODE_COOKED; return DI_OK; }
    if (id == PID(DIPROP_JOYSTICKID)) { ((LPDIPROPDWORD)h)->dwData = 0; return DI_OK; }
    if (id == PID(DIPROP_VIDPID)) { ((LPDIPROPDWORD)h)->dwData = MAKELONG(cfg.vid, cfg.pid); return DI_OK; }
    if (id == PID(DIPROP_FFGAIN)) { ((LPDIPROPDWORD)h)->dwData = 10000; return DI_OK; }
    if (id == PID(DIPROP_AUTOCENTER)) { ((LPDIPROPDWORD)h)->dwData = DIPROPAUTOCENTER_OFF; return DI_OK; }
    if (id == PID(DIPROP_PRODUCTNAME) || id == PID(DIPROP_INSTANCENAME)) { lstrcpynW(((LPDIPROPSTRING)h)->wsz, cfg.name, MAX_PATH); return DI_OK; }
    if (id == PID(DIPROP_TYPENAME)) {
        WCHAR t[64]; wsprintfW(t, L"VID_%04X&PID_%04X", cfg.vid, cfg.pid);
        lstrcpynW(((LPDIPROPSTRING)h)->wsz, t, MAX_PATH); return DI_OK;
    }
    if (id == PID(DIPROP_GUIDANDPATH)) {
        LPDIPROPGUIDANDPATH g = (LPDIPROPGUIDANDPATH)h; memset(&g->guidClass, 0, sizeof(GUID));
        wsprintfW(g->wszPath, L"\\\\?\\hid#vid_%04x&pid_%04x#orbispad", cfg.vid, cfg.pid); return DI_OK;
    }
    return DIERR_UNSUPPORTED;
}

static HRESULT WINAPI d_SetProperty(void *This, REFGUID prop, LPCDIPROPHEADER h)
{
    struct pad_dev *d = DEV(This);
    ULONG_PTR id = (ULONG_PTR)prop;
    if (!h) return DIERR_INVALIDPARAM;
    if (id > 0xffff) return DIERR_UNSUPPORTED;
    int oi = find_obj(h->dwObj, h->dwHow, d);
    if (id == PID(DIPROP_RANGE)) {
        LPCDIPROPRANGE r = (LPCDIPROPRANGE)h;
        logmsg("SetProperty RANGE obj=%lx how=%lu -> %d [%ld..%ld]", h->dwObj, h->dwHow, oi, r->lMin, r->lMax);
        if (oi == -1) return DIERR_OBJECTNOTFOUND;
        if (r->lMin > r->lMax) return DIERR_INVALIDPARAM;
        for (int i = 0; i < nobjs; i++) if (objs[i].kind == OBJ_AXIS && (oi == -2 || oi == i)) { d->range_min[i] = r->lMin; d->range_max[i] = r->lMax; }
        return DI_OK;
    }
    if (id == PID(DIPROP_DEADZONE) || id == PID(DIPROP_SATURATION)) {
        DWORD v = ((LPCDIPROPDWORD)h)->dwData; int dz = id == PID(DIPROP_DEADZONE);
        logmsg("SetProperty %s obj=%lx how=%lu -> %d = %lu", dz ? "DEADZONE" : "SATURATION", h->dwObj, h->dwHow, oi, v);
        if (oi == -1) return DIERR_OBJECTNOTFOUND;
        if (v > 10000) return DIERR_INVALIDPARAM;
        for (int i = 0; i < nobjs; i++) if (objs[i].kind == OBJ_AXIS && (oi == -2 || oi == i)) { if (dz) d->deadzone[i] = v; else d->saturation[i] = v; }
        return DI_OK;
    }
    if (id == PID(DIPROP_BUFFERSIZE)) {
        DWORD v = ((LPCDIPROPDWORD)h)->dwData;
        logmsg("SetProperty BUFFERSIZE %lu", v);
        if (v > 4096) v = 4096;
        free(d->buf); d->buf = v ? calloc(v, sizeof(DIDEVICEOBJECTDATA)) : NULL;
        d->buffer_size = d->buf ? v : 0; d->buf_n = d->buf_head = 0; return DI_OK;
    }
    if (id == PID(DIPROP_AXISMODE) || id == PID(DIPROP_CALIBRATIONMODE) || id == PID(DIPROP_AUTOCENTER) || id == PID(DIPROP_FFGAIN)) {
        logmsg("SetProperty %lu (accepted)", (unsigned long)id); return DI_OK;
    }
    logmsg("SetProperty %lu unsupported", (unsigned long)id);
    return DIERR_UNSUPPORTED;
}

static HRESULT WINAPI d_Acquire(void *This)
{
    struct pad_dev *d = DEV(This);
    if (d->acquired) return S_FALSE;
    d->acquired = 1; d->have_last = 0; d->buf_n = d->buf_head = 0;
    logmsg("Acquire");
    return DI_OK;
}
static HRESULT WINAPI d_Unacquire(void *This)
{
    struct pad_dev *d = DEV(This);
    if (!d->acquired) return DI_NOEFFECT;
    d->acquired = 0; logmsg("Unacquire"); return DI_OK;
}
static HRESULT WINAPI d_GetDeviceState(void *This, DWORD size, LPVOID data)
{
    struct pad_dev *d = DEV(This);
    if (!data) return DIERR_INVALIDPARAM;
    if (!d->acquired) return DIERR_NOTACQUIRED;
    note_poll(); pulse_on_poll();
    if (size != d->state_size && d->calls_state < 3) logmsg("GetDeviceState size %lu != format %lu", size, d->state_size);
    struct pstate p; LONG vals[MAX_OBJS];
    get_pstate(&p); fill_state(d, &p, vals);
    write_state(d, vals, data, size);
    if (cfg.log && (d->calls_state++ % 300) == 0) {
        char b[400]; int n = 0;
        for (int i = 0; i < nobjs && n < 360; i++) n += snprintf(b + n, sizeof(b) - n, "%ld ", vals[i]);
        logmsg("GetDeviceState #%lu size=%lu vals: %s", d->calls_state, size, b);
        if (cfg.spy & 2) { u_report(); }
    }
    return DI_OK;
}
static HRESULT WINAPI d_GetDeviceData(void *This, DWORD cb, LPDIDEVICEOBJECTDATA rgdod, LPDWORD inout, DWORD flags)
{
    struct pad_dev *d = DEV(This);
    if (!inout) return DIERR_INVALIDPARAM;
    if (!d->acquired) return DIERR_NOTACQUIRED;
    if (!d->buf) return DIERR_NOTBUFFERED;
    note_poll(); pulse_on_poll();
    update_buffer(d);
    DWORD want = *inout, n = 0;
    if (!rgdod) {
        n = d->buf_n < want ? d->buf_n : want;
        if (!(flags & DIGDD_PEEK)) { d->buf_head = (d->buf_head + n) % d->buffer_size; d->buf_n -= n; }
        *inout = n; return DI_OK;
    }
    while (n < want && n < d->buf_n) {
        DIDEVICEOBJECTDATA *src = &d->buf[(d->buf_head + n) % d->buffer_size];
        memcpy((BYTE *)rgdod + n * cb, src, cb < sizeof(*src) ? cb : sizeof(*src));
        n++;
    }
    if (!(flags & DIGDD_PEEK)) { d->buf_head = (d->buf_head + n) % d->buffer_size; d->buf_n -= n; }
    *inout = n;
    return DI_OK;
}

static HRESULT WINAPI d_SetDataFormat(void *This, LPCDIDATAFORMAT f)
{
    struct pad_dev *d = DEV(This);
    if (!f || f->dwObjSize != sizeof(DIOBJECTDATAFORMAT)) return DIERR_INVALIDPARAM;
    if (d->acquired) return DIERR_ACQUIRED;
    int used[MAX_OBJS] = {0};
    d->nfmt = 0; d->state_size = f->dwDataSize; d->npov_unmapped = 0;
    logmsg("SetDataFormat size=%lu objs=%lu flags=%lx", f->dwDataSize, f->dwNumObjs, f->dwFlags);
    for (DWORD k = 0; k < f->dwNumObjs; k++) {
        const DIOBJECTDATAFORMAT *of = &f->rgodf[k];
        DWORD want_type = DIDFT_GETTYPE(of->dwType) & 0xff;
        int any = (of->dwType & DIDFT_INSTANCEMASK) == DIDFT_ANYINSTANCE;
        int inst = DIDFT_GETINSTANCE(of->dwType);
        int found = -1;
        for (int i = 0; i < nobjs && found < 0; i++) {
            if (used[i]) continue;
            if (of->pguid && !IsEqualGUID(of->pguid, objs[i].guid)) continue;
            if (want_type && !(DIDFT_GETTYPE(objs[i].type) & want_type)) continue;
            if (!any && objs[i].index != inst) continue;
            found = i;
        }
        if (found >= 0) { used[found] = 1; d->fmt[d->nfmt].obj = found; d->fmt[d->nfmt].ofs = of->dwOfs; d->nfmt++; }
        else if ((of->pguid && IsEqualGUID(of->pguid, &GUID_POV)) || (want_type & DIDFT_POV)) {
            if (d->npov_unmapped < 4) d->pov_unmapped[d->npov_unmapped++] = of->dwOfs;
        }
        if (cfg.log >= 2 || k < 16)
            logmsg("  fmt[%lu] ofs=%lu type=%08lx guid=%s -> %d", k, of->dwOfs, of->dwType,
                   !of->pguid ? "-" : IsEqualGUID(of->pguid, &GUID_POV) ? "pov" : IsEqualGUID(of->pguid, &GUID_Button) ? "button" : "axis",
                   found);
    }
    logmsg("SetDataFormat mapped %d of %lu objects", d->nfmt, f->dwNumObjs);
    return DI_OK;
}
static HRESULT WINAPI d_SetEventNotification(void *This, HANDLE e) { DEV(This)->event = e; return DI_OK; }
static HRESULT WINAPI d_SetCooperativeLevel(void *This, HWND w, DWORD flags) { (void)This; logmsg("SetCooperativeLevel hwnd=%p flags=%lx", w, flags); return DI_OK; }

static HRESULT get_object_info(void *This, void *out, DWORD obj, DWORD how, int wide)
{
    struct pad_dev *d = DEV(This);
    int oi = find_obj(obj, how, d);
    logmsg("GetObjectInfo obj=%lx how=%lu -> %d", obj, how, oi);
    if (oi < 0) return DIERR_OBJECTNOTFOUND;
    if (wide) {
        DIDEVICEOBJECTINSTANCEW *w = out; DWORD sz = w->dwSize;
        if (sz != sizeof(*w) && sz != sizeof(DIDEVICEOBJECTINSTANCE_DX3W)) return DIERR_INVALIDPARAM;
        fill_objinst(d, oi, w, sz);
    } else {
        DIDEVICEOBJECTINSTANCEA *a = out; DWORD sz = a->dwSize;
        if (sz != sizeof(*a) && sz != sizeof(DIDEVICEOBJECTINSTANCE_DX3A)) return DIERR_INVALIDPARAM;
        DIDEVICEOBJECTINSTANCEW w; fill_objinst(d, oi, &w, sizeof(w)); objinst_w2a(&w, a, sz);
    }
    return DI_OK;
}
static HRESULT WINAPI d_GetObjectInfoW(void *This, LPDIDEVICEOBJECTINSTANCEW o, DWORD obj, DWORD how) { return get_object_info(This, o, obj, how, 1); }
static HRESULT WINAPI d_GetObjectInfoA(void *This, LPDIDEVICEOBJECTINSTANCEA o, DWORD obj, DWORD how) { return get_object_info(This, o, obj, how, 0); }

static void fill_devinst_w(DIDEVICEINSTANCEW *w, DWORD size)
{
    memset(w, 0, size); w->dwSize = size;
    w->guidInstance = PAD_INSTANCE; w->guidProduct = pad_product(); w->dwDevType = cfg.devtype;
    lstrcpynW(w->tszInstanceName, cfg.name, MAX_PATH); lstrcpynW(w->tszProductName, cfg.name, MAX_PATH);
    if (size >= sizeof(DIDEVICEINSTANCEW)) { w->wUsagePage = 1; w->wUsage = (cfg.devtype & 0xff) == DI8DEVTYPE_JOYSTICK ? 4 : 5; }
}
static void devinst_w2a(const DIDEVICEINSTANCEW *w, DIDEVICEINSTANCEA *a, DWORD size)
{
    memset(a, 0, size); a->dwSize = size;
    a->guidInstance = w->guidInstance; a->guidProduct = w->guidProduct; a->dwDevType = w->dwDevType;
    WideCharToMultiByte(CP_ACP, 0, w->tszInstanceName, -1, a->tszInstanceName, MAX_PATH, NULL, NULL);
    WideCharToMultiByte(CP_ACP, 0, w->tszProductName, -1, a->tszProductName, MAX_PATH, NULL, NULL);
    if (size >= sizeof(DIDEVICEINSTANCEA)) { a->wUsagePage = w->wUsagePage; a->wUsage = w->wUsage; }
}
static HRESULT WINAPI d_GetDeviceInfoW(void *This, LPDIDEVICEINSTANCEW w)
{
    (void)This;
    if (!w || (w->dwSize != sizeof(*w) && w->dwSize != sizeof(DIDEVICEINSTANCE_DX3W))) return DIERR_INVALIDPARAM;
    fill_devinst_w(w, w->dwSize); logmsg("GetDeviceInfo(W)"); return DI_OK;
}
static HRESULT WINAPI d_GetDeviceInfoA(void *This, LPDIDEVICEINSTANCEA a)
{
    (void)This;
    if (!a || (a->dwSize != sizeof(*a) && a->dwSize != sizeof(DIDEVICEINSTANCE_DX3A))) return DIERR_INVALIDPARAM;
    DIDEVICEINSTANCEW w; fill_devinst_w(&w, sizeof(w)); devinst_w2a(&w, a, a->dwSize); logmsg("GetDeviceInfo(A)"); return DI_OK;
}
static HRESULT WINAPI d_RunControlPanel(void *This, HWND w, DWORD f) { (void)This; (void)w; (void)f; return DI_OK; }
static HRESULT WINAPI d_Initialize(void *This, HINSTANCE h, DWORD v, REFGUID g) { (void)This; (void)h; (void)v; (void)g; return DI_OK; }
static HRESULT WINAPI d_CreateEffect(void *This, REFGUID g, LPCDIEFFECT e, LPDIRECTINPUTEFFECT *o, LPUNKNOWN u) { (void)This; (void)g; (void)e; (void)u; if (o) *o = NULL; return DIERR_UNSUPPORTED; }
static HRESULT WINAPI d_EnumEffects(void *This, void *cb, LPVOID r, DWORD t) { (void)This; (void)cb; (void)r; (void)t; return DI_OK; }
static HRESULT WINAPI d_GetEffectInfo(void *This, void *i, REFGUID g) { (void)This; (void)i; (void)g; return DIERR_DEVICENOTREG; }
static HRESULT WINAPI d_GetForceFeedbackState(void *This, LPDWORD s) { (void)This; if (s) *s = DIGFFS_EMPTY | DIGFFS_STOPPED | DIGFFS_ACTUATORSOFF | DIGFFS_POWEROFF; return DIERR_UNSUPPORTED; }
static HRESULT WINAPI d_SendForceFeedbackCommand(void *This, DWORD f) { (void)This; (void)f; return DIERR_UNSUPPORTED; }
static HRESULT WINAPI d_EnumCreatedEffectObjects(void *This, LPDIENUMCREATEDEFFECTOBJECTSCALLBACK cb, LPVOID r, DWORD f) { (void)This; (void)cb; (void)r; (void)f; return DI_OK; }
static HRESULT WINAPI d_Escape(void *This, LPDIEFFESCAPE e) { (void)This; (void)e; return DIERR_UNSUPPORTED; }
static HRESULT WINAPI d_Poll(void *This) { struct pad_dev *d = DEV(This); if (!d->acquired) return DIERR_NOTACQUIRED; note_poll(); if (d->buf) update_buffer(d); return DI_OK; }
static HRESULT WINAPI d_SendDeviceData(void *This, DWORD cb, LPCDIDEVICEOBJECTDATA r, LPDWORD io, DWORD f) { (void)This; (void)cb; (void)r; (void)f; if (io) *io = 0; return DI_OK; }
static HRESULT WINAPI d_EnumEffectsInFile(void *This, const void *f, LPDIENUMEFFECTSINFILECALLBACK cb, LPVOID r, DWORD fl) { (void)This; (void)f; (void)cb; (void)r; (void)fl; return DI_OK; }
static HRESULT WINAPI d_WriteEffectToFile(void *This, const void *f, DWORD n, LPDIFILEEFFECT e, DWORD fl) { (void)This; (void)f; (void)n; (void)e; (void)fl; return DIERR_UNSUPPORTED; }
static HRESULT WINAPI d_BuildActionMap(void *This, void *a, const void *u, DWORD f) { (void)This; (void)a; (void)u; (void)f; return DIERR_UNSUPPORTED; }
static HRESULT WINAPI d_SetActionMap(void *This, void *a, const void *u, DWORD f) { (void)This; (void)a; (void)u; (void)f; return DIERR_UNSUPPORTED; }
static HRESULT WINAPI d_GetImageInfo(void *This, void *i) { (void)This; (void)i; return DIERR_UNSUPPORTED; }

static const void *vt_dev_w[] = {
    d_QueryInterface, d_AddRef, d_Release, d_GetCapabilities, d_EnumObjectsW, d_GetProperty, d_SetProperty,
    d_Acquire, d_Unacquire, d_GetDeviceState, d_GetDeviceData, d_SetDataFormat, d_SetEventNotification,
    d_SetCooperativeLevel, d_GetObjectInfoW, d_GetDeviceInfoW, d_RunControlPanel, d_Initialize, d_CreateEffect,
    d_EnumEffects, d_GetEffectInfo, d_GetForceFeedbackState, d_SendForceFeedbackCommand, d_EnumCreatedEffectObjects,
    d_Escape, d_Poll, d_SendDeviceData, d_EnumEffectsInFile, d_WriteEffectToFile, d_BuildActionMap, d_SetActionMap,
    d_GetImageInfo};
static const void *vt_dev_a[] = {
    d_QueryInterface, d_AddRef, d_Release, d_GetCapabilities, d_EnumObjectsA, d_GetProperty, d_SetProperty,
    d_Acquire, d_Unacquire, d_GetDeviceState, d_GetDeviceData, d_SetDataFormat, d_SetEventNotification,
    d_SetCooperativeLevel, d_GetObjectInfoA, d_GetDeviceInfoA, d_RunControlPanel, d_Initialize, d_CreateEffect,
    d_EnumEffects, d_GetEffectInfo, d_GetForceFeedbackState, d_SendForceFeedbackCommand, d_EnumCreatedEffectObjects,
    d_Escape, d_Poll, d_SendDeviceData, d_EnumEffectsInFile, d_WriteEffectToFile, d_BuildActionMap, d_SetActionMap,
    d_GetImageInfo};

static void *create_pad(int wide)
{
    struct pad_dev *d = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*d));
    if (!d) return NULL;
    d->vtbl = wide ? (const void *)vt_dev_w : (const void *)vt_dev_a;
    d->ref = 1; d->wide = wide;
    for (int i = 0; i < nobjs; i++) { d->range_min[i] = 0; d->range_max[i] = 65535; d->deadzone[i] = 0; d->saturation[i] = 10000; }
    set_default_format(d);
    logmsg("created virtual pad (%s)", wide ? "W" : "A");
    return d;
}

/* ------------------------------------------------------------------ real device spy (keyboard / mouse) */

/* The game's own keyboard/mouse devices are wrapped so we can see how it uses them
 * (menus vs gameplay). Every method forwards to the real device. */
struct spy_dev { const void *vtbl; IDirectInputDevice8W *real; LONG ref; int kind; /* 1 kbd, 2 mouse */ };
static volatile LONG spy_mouse_coop;
#define SPY(This) ((struct spy_dev *)(This))
#define RV(This) (SPY(This)->real)
#define FW(name, args, ...) static HRESULT WINAPI s_##name args { return RV(This)->lpVtbl->name(RV(This), __VA_ARGS__); }
static HRESULT WINAPI s_QueryInterface(void *This, REFIID iid, void **out)
{
    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IDirectInputDevice8W) || IsEqualGUID(iid, &IID_IDirectInputDevice8A)) {
        InterlockedIncrement(&SPY(This)->ref); *out = This; return S_OK;
    }
    return RV(This)->lpVtbl->QueryInterface(RV(This), iid, out);
}
static ULONG WINAPI s_AddRef(void *This) { return InterlockedIncrement(&SPY(This)->ref); }
static ULONG WINAPI s_Release(void *This)
{
    LONG r = InterlockedDecrement(&SPY(This)->ref);
    if (!r) { RV(This)->lpVtbl->Release(RV(This)); HeapFree(GetProcessHeap(), 0, This); }
    return r;
}
FW(GetCapabilities, (void *This, LPDIDEVCAPS a), a)
FW(EnumObjects, (void *This, LPDIENUMDEVICEOBJECTSCALLBACKW a, LPVOID b, DWORD c), a, b, c)
FW(GetProperty, (void *This, REFGUID a, LPDIPROPHEADER b), a, b)
FW(SetProperty, (void *This, REFGUID a, LPCDIPROPHEADER b), a, b)
static HRESULT WINAPI s_Acquire(void *This)
{
    HRESULT hr = RV(This)->lpVtbl->Acquire(RV(This));
    if (SUCCEEDED(hr)) {
        if (SPY(This)->kind == 2 && !InterlockedExchange(&spy_mouse_acquired, 1)) logmsg("mouse Acquire hr=%lx", hr);
        if (SPY(This)->kind == 1 && !InterlockedExchange(&spy_kbd_acquired, 1)) logmsg("keyboard Acquire hr=%lx", hr);
    }
    return hr;
}
static HRESULT WINAPI s_Unacquire(void *This)
{
    HRESULT hr = RV(This)->lpVtbl->Unacquire(RV(This));
    if (SPY(This)->kind == 2 && InterlockedExchange(&spy_mouse_acquired, 0)) logmsg("mouse Unacquire");
    if (SPY(This)->kind == 1 && InterlockedExchange(&spy_kbd_acquired, 0)) logmsg("keyboard Unacquire");
    return hr;
}
static HRESULT WINAPI s_GetDeviceState(void *This, DWORD a, LPVOID b)
{
    if (SPY(This)->kind == 2) InterlockedIncrement(&spy_mouse_reads);
    return RV(This)->lpVtbl->GetDeviceState(RV(This), a, b);
}
static HRESULT WINAPI s_GetDeviceData(void *This, DWORD a, LPDIDEVICEOBJECTDATA b, LPDWORD c, DWORD d)
{
    if (SPY(This)->kind == 2) InterlockedIncrement(&spy_mouse_reads);
    return RV(This)->lpVtbl->GetDeviceData(RV(This), a, b, c, d);
}
FW(SetDataFormat, (void *This, LPCDIDATAFORMAT a), a)
FW(SetEventNotification, (void *This, HANDLE a), a)
static HRESULT WINAPI s_SetCooperativeLevel(void *This, HWND a, DWORD b)
{
    logmsg("%s SetCooperativeLevel flags=%lx", SPY(This)->kind == 2 ? "mouse" : "keyboard", b);
    if (SPY(This)->kind == 2) spy_mouse_coop = b;
    return RV(This)->lpVtbl->SetCooperativeLevel(RV(This), a, b);
}
FW(GetObjectInfo, (void *This, LPDIDEVICEOBJECTINSTANCEW a, DWORD b, DWORD c), a, b, c)
FW(GetDeviceInfo, (void *This, LPDIDEVICEINSTANCEW a), a)
FW(RunControlPanel, (void *This, HWND a, DWORD b), a, b)
FW(Initialize, (void *This, HINSTANCE a, DWORD b, REFGUID c), a, b, c)
FW(CreateEffect, (void *This, REFGUID a, LPCDIEFFECT b, LPDIRECTINPUTEFFECT *c, LPUNKNOWN d), a, b, c, d)
FW(EnumEffects, (void *This, LPDIENUMEFFECTSCALLBACKW a, LPVOID b, DWORD c), a, b, c)
FW(GetEffectInfo, (void *This, LPDIEFFECTINFOW a, REFGUID b), a, b)
FW(GetForceFeedbackState, (void *This, LPDWORD a), a)
FW(SendForceFeedbackCommand, (void *This, DWORD a), a)
FW(EnumCreatedEffectObjects, (void *This, LPDIENUMCREATEDEFFECTOBJECTSCALLBACK a, LPVOID b, DWORD c), a, b, c)
FW(Escape, (void *This, LPDIEFFESCAPE a), a)
static HRESULT WINAPI s_Poll(void *This) { return RV(This)->lpVtbl->Poll(RV(This)); }
FW(SendDeviceData, (void *This, DWORD a, LPCDIDEVICEOBJECTDATA b, LPDWORD c, DWORD d), a, b, c, d)
FW(EnumEffectsInFile, (void *This, LPCWSTR a, LPDIENUMEFFECTSINFILECALLBACK b, LPVOID c, DWORD d), a, b, c, d)
FW(WriteEffectToFile, (void *This, LPCWSTR a, DWORD b, LPDIFILEEFFECT c, DWORD d), a, b, c, d)
FW(BuildActionMap, (void *This, LPDIACTIONFORMATW a, LPCWSTR b, DWORD c), a, b, c)
FW(SetActionMap, (void *This, LPDIACTIONFORMATW a, LPCWSTR b, DWORD c), a, b, c)
FW(GetImageInfo, (void *This, LPDIDEVICEIMAGEINFOHEADERW a), a)
static const void *vt_spy[] = {
    s_QueryInterface, s_AddRef, s_Release, s_GetCapabilities, s_EnumObjects, s_GetProperty, s_SetProperty,
    s_Acquire, s_Unacquire, s_GetDeviceState, s_GetDeviceData, s_SetDataFormat, s_SetEventNotification,
    s_SetCooperativeLevel, s_GetObjectInfo, s_GetDeviceInfo, s_RunControlPanel, s_Initialize, s_CreateEffect,
    s_EnumEffects, s_GetEffectInfo, s_GetForceFeedbackState, s_SendForceFeedbackCommand, s_EnumCreatedEffectObjects,
    s_Escape, s_Poll, s_SendDeviceData, s_EnumEffectsInFile, s_WriteEffectToFile, s_BuildActionMap, s_SetActionMap,
    s_GetImageInfo};

static void *spy_wrap(void *real, REFGUID g)
{
    int kind = IsEqualGUID(g, &GUID_SysMouse) ? 2 : IsEqualGUID(g, &GUID_SysKeyboard) ? 1 : 0;
    if (!(cfg.spy & 1) || !kind || !real) return real;
    struct spy_dev *s = HeapAlloc(GetProcessHeap(), 0, sizeof(*s));
    if (!s) return real;
    s->vtbl = vt_spy; s->real = real; s->ref = 1; s->kind = kind;
    logmsg("wrapped %s device", kind == 2 ? "mouse" : "keyboard");
    return s;
}

/* ------------------------------------------------------------------ IDirectInput8 wrapper */

static BOOL wants_pads(DWORD type)
{
    return type == DI8DEVCLASS_ALL || type == DI8DEVCLASS_GAMECTRL || (type & 0xff) == DI8DEVTYPE_GAMEPAD ||
           (type & 0xff) == DI8DEVTYPE_JOYSTICK;
}

static int is_real_gamectrl(DWORD devtype)
{
    DWORD t = devtype & 0xff;
    return t == DI8DEVTYPE_JOYSTICK || t == DI8DEVTYPE_GAMEPAD || t == DI8DEVTYPE_DRIVING || t == DI8DEVTYPE_FLIGHT || t == DI8DEVTYPE_1STPERSON ||
           t == DIDEVTYPE_JOYSTICK;
}
struct hide_ctx { void *cb; void *ref; };
static BOOL CALLBACK hide_cb_w(LPCDIDEVICEINSTANCEW i, LPVOID r)
{
    struct hide_ctx *c = r;
    if (is_real_gamectrl(i->dwDevType)) return DIENUM_CONTINUE;
    return ((LPDIENUMDEVICESCALLBACKW)c->cb)(i, c->ref);
}
static BOOL CALLBACK hide_cb_a(LPCDIDEVICEINSTANCEA i, LPVOID r)
{
    struct hide_ctx *c = r;
    if (is_real_gamectrl(i->dwDevType)) return DIENUM_CONTINUE;
    return ((LPDIENUMDEVICESCALLBACKA)c->cb)(i, c->ref);
}

typedef struct { const void *vtbl; IUnknown *real; LONG ref; int wide; } wrap_di;
#define REAL_W(This) ((IDirectInput8W *)((wrap_di *)(This))->real)
#define REAL_A(This) ((IDirectInput8A *)((wrap_di *)(This))->real)

static HRESULT WINAPI w_QueryInterface(void *This, REFIID iid, void **out)
{
    wrap_di *w = This;
    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, w->wide ? &IID_IDirectInput8W : &IID_IDirectInput8A)) { InterlockedIncrement(&w->ref); *out = This; return S_OK; }
    return w->real->lpVtbl->QueryInterface(w->real, iid, out);
}
static ULONG WINAPI w_AddRef(void *This) { return InterlockedIncrement(&((wrap_di *)This)->ref); }
static ULONG WINAPI w_Release(void *This)
{
    wrap_di *w = This; LONG r = InterlockedDecrement(&w->ref);
    if (!r) { w->real->lpVtbl->Release(w->real); HeapFree(GetProcessHeap(), 0, w); }
    return r;
}
static HRESULT WINAPI w_CreateDeviceW(void *This, REFGUID g, LPDIRECTINPUTDEVICE8W *out, LPUNKNOWN outer)
{
    if (g && IsEqualGUID(g, &PAD_INSTANCE)) { if (!out) return DIERR_INVALIDPARAM; *out = create_pad(1); return *out ? DI_OK : E_OUTOFMEMORY; }
    HRESULT hr = IDirectInput8_CreateDevice(REAL_W(This), g, out, outer);
    if (SUCCEEDED(hr) && out && !outer) *out = spy_wrap(*out, g);
    return hr;
}
static HRESULT WINAPI w_CreateDeviceA(void *This, REFGUID g, LPDIRECTINPUTDEVICE8A *out, LPUNKNOWN outer)
{
    if (g && IsEqualGUID(g, &PAD_INSTANCE)) { if (!out) return DIERR_INVALIDPARAM; *out = create_pad(0); return *out ? DI_OK : E_OUTOFMEMORY; }
    HRESULT hr = IDirectInput8_CreateDevice(REAL_A(This), g, out, outer);
    if (SUCCEEDED(hr) && out && !outer) *out = spy_wrap(*out, g);
    return hr;
}
static HRESULT WINAPI w_EnumDevicesW(void *This, DWORD type, LPDIENUMDEVICESCALLBACKW cb, LPVOID ref, DWORD flags)
{
    logmsg("EnumDevices(W) type=%lx flags=%lx", type, flags);
    if (cb && wants_pads(type) && !(flags & DIEDFL_FORCEFEEDBACK)) {
        DIDEVICEINSTANCEW di; fill_devinst_w(&di, sizeof(di));
        if (cb(&di, ref) == DIENUM_STOP) return DI_OK;
    }
    if (cfg.hide_real && cb) { struct hide_ctx c = {(void *)cb, ref}; return IDirectInput8_EnumDevices(REAL_W(This), type, hide_cb_w, &c, flags); }
    return IDirectInput8_EnumDevices(REAL_W(This), type, cb, ref, flags);
}
static HRESULT WINAPI w_EnumDevicesA(void *This, DWORD type, LPDIENUMDEVICESCALLBACKA cb, LPVOID ref, DWORD flags)
{
    logmsg("EnumDevices(A) type=%lx flags=%lx", type, flags);
    if (cb && wants_pads(type) && !(flags & DIEDFL_FORCEFEEDBACK)) {
        DIDEVICEINSTANCEW w; DIDEVICEINSTANCEA a; fill_devinst_w(&w, sizeof(w)); devinst_w2a(&w, &a, sizeof(a));
        if (cb(&a, ref) == DIENUM_STOP) return DI_OK;
    }
    if (cfg.hide_real && cb) { struct hide_ctx c = {(void *)cb, ref}; return IDirectInput8_EnumDevices(REAL_A(This), type, hide_cb_a, &c, flags); }
    return IDirectInput8_EnumDevices(REAL_A(This), type, cb, ref, flags);
}
static HRESULT WINAPI w_GetDeviceStatus(void *This, REFGUID g)
{
    if (g && IsEqualGUID(g, &PAD_INSTANCE)) return DI_OK;
    return IDirectInput8_GetDeviceStatus(REAL_W(This), g);
}
static HRESULT WINAPI w_RunControlPanel(void *This, HWND h, DWORD f) { return IDirectInput8_RunControlPanel(REAL_W(This), h, f); }
static HRESULT WINAPI w_Initialize(void *This, HINSTANCE h, DWORD v) { return IDirectInput8_Initialize(REAL_W(This), h, v); }
static HRESULT WINAPI w_FindDeviceW(void *This, REFGUID g, LPCWSTR n, LPGUID o) { return IDirectInput8_FindDevice(REAL_W(This), g, n, o); }
static HRESULT WINAPI w_FindDeviceA(void *This, REFGUID g, LPCSTR n, LPGUID o) { return IDirectInput8_FindDevice(REAL_A(This), g, n, o); }
static HRESULT WINAPI w_EnumBySemW(void *This, LPCWSTR u, LPDIACTIONFORMATW a, LPDIENUMDEVICESBYSEMANTICSCBW cb, LPVOID r, DWORD f) { return IDirectInput8_EnumDevicesBySemantics(REAL_W(This), u, a, cb, r, f); }
static HRESULT WINAPI w_EnumBySemA(void *This, LPCSTR u, LPDIACTIONFORMATA a, LPDIENUMDEVICESBYSEMANTICSCBA cb, LPVOID r, DWORD f) { return IDirectInput8_EnumDevicesBySemantics(REAL_A(This), u, a, cb, r, f); }
static HRESULT WINAPI w_ConfigureW(void *This, LPDICONFIGUREDEVICESCALLBACK cb, LPDICONFIGUREDEVICESPARAMSW p, DWORD f, LPVOID r) { return IDirectInput8_ConfigureDevices(REAL_W(This), cb, p, f, r); }
static HRESULT WINAPI w_ConfigureA(void *This, LPDICONFIGUREDEVICESCALLBACK cb, LPDICONFIGUREDEVICESPARAMSA p, DWORD f, LPVOID r) { return IDirectInput8_ConfigureDevices(REAL_A(This), cb, p, f, r); }

static const void *vt_di_w[] = {w_QueryInterface, w_AddRef, w_Release, w_CreateDeviceW, w_EnumDevicesW, w_GetDeviceStatus,
                                w_RunControlPanel, w_Initialize, w_FindDeviceW, w_EnumBySemW, w_ConfigureW};
static const void *vt_di_a[] = {w_QueryInterface, w_AddRef, w_Release, w_CreateDeviceA, w_EnumDevicesA, w_GetDeviceStatus,
                                w_RunControlPanel, w_Initialize, w_FindDeviceA, w_EnumBySemA, w_ConfigureA};

/* ------------------------------------------------------------------ entry points */

typedef HRESULT(WINAPI *create_fn)(HINSTANCE, DWORD, REFIID, LPVOID *, LPUNKNOWN);
static create_fn real_create;
/* ------------------------------------------------------------------ user32 call counters (menu detection research) */

#include <tlhelp32.h>
enum { U_GETCURSORPOS, U_SETCURSORPOS, U_CLIPCURSOR, U_SHOWCURSOR, U_GETASYNCKEY, U_GETKEYSTATE, U_SETCAPTURE, U_RELEASECAPTURE,
       U_SETCURSOR, U_PEEKMSG, U_GETKEYBOARDSTATE, U_COUNT };
static const char *u_names[U_COUNT] = {"GetCursorPos", "SetCursorPos", "ClipCursor", "ShowCursor", "GetAsyncKeyState", "GetKeyState",
                                       "SetCapture", "ReleaseCapture", "SetCursor", "PeekMessageW", "GetKeyboardState"};
static volatile LONG u_count[U_COUNT];
static void *u_real[U_COUNT];
static volatile LONG u_showcursor_level = 0x7fffffff;

static BOOL WINAPI h_GetCursorPos(LPPOINT p) { InterlockedIncrement(&u_count[U_GETCURSORPOS]); return ((BOOL(WINAPI *)(LPPOINT))u_real[U_GETCURSORPOS])(p); }
static BOOL WINAPI h_SetCursorPos(int x, int y) { InterlockedIncrement(&u_count[U_SETCURSORPOS]); return ((BOOL(WINAPI *)(int, int))u_real[U_SETCURSORPOS])(x, y); }
static BOOL WINAPI h_ClipCursor(const RECT *r) { InterlockedIncrement(&u_count[U_CLIPCURSOR]); return ((BOOL(WINAPI *)(const RECT *))u_real[U_CLIPCURSOR])(r); }
static int WINAPI h_ShowCursor(BOOL s) { InterlockedIncrement(&u_count[U_SHOWCURSOR]); int r = ((int(WINAPI *)(BOOL))u_real[U_SHOWCURSOR])(s); u_showcursor_level = r; return r; }
static SHORT WINAPI h_GetAsyncKeyState(int k) { InterlockedIncrement(&u_count[U_GETASYNCKEY]); return ((SHORT(WINAPI *)(int))u_real[U_GETASYNCKEY])(k); }
static SHORT WINAPI h_GetKeyState(int k) { InterlockedIncrement(&u_count[U_GETKEYSTATE]); return ((SHORT(WINAPI *)(int))u_real[U_GETKEYSTATE])(k); }
static HWND WINAPI h_SetCapture(HWND w) { InterlockedIncrement(&u_count[U_SETCAPTURE]); return ((HWND(WINAPI *)(HWND))u_real[U_SETCAPTURE])(w); }
static BOOL WINAPI h_ReleaseCapture(void) { InterlockedIncrement(&u_count[U_RELEASECAPTURE]); return ((BOOL(WINAPI *)(void))u_real[U_RELEASECAPTURE])(); }
static HCURSOR WINAPI h_SetCursor(HCURSOR c) { InterlockedIncrement(&u_count[U_SETCURSOR]); return ((HCURSOR(WINAPI *)(HCURSOR))u_real[U_SETCURSOR])(c); }
static BOOL WINAPI h_PeekMessageW(LPMSG m, HWND w, UINT a, UINT b, UINT r) { InterlockedIncrement(&u_count[U_PEEKMSG]); return ((BOOL(WINAPI *)(LPMSG, HWND, UINT, UINT, UINT))u_real[U_PEEKMSG])(m, w, a, b, r); }
static BOOL WINAPI h_GetKeyboardState(PBYTE k) { InterlockedIncrement(&u_count[U_GETKEYBOARDSTATE]); return ((BOOL(WINAPI *)(PBYTE))u_real[U_GETKEYBOARDSTATE])(k); }
static void *u_hooks[U_COUNT] = {h_GetCursorPos, h_SetCursorPos, h_ClipCursor, h_ShowCursor, h_GetAsyncKeyState, h_GetKeyState,
                                 h_SetCapture, h_ReleaseCapture, h_SetCursor, h_PeekMessageW, h_GetKeyboardState};

static void iat_patch_module(HMODULE m)
{
    BYTE *base = (BYTE *)m;
    IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return;
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(base + dos->e_lfanew);
    IMAGE_DATA_DIRECTORY *dir = &nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir->VirtualAddress) return;
    for (IMAGE_IMPORT_DESCRIPTOR *d = (IMAGE_IMPORT_DESCRIPTOR *)(base + dir->VirtualAddress); d->Name; d++) {
        if (_stricmp((char *)(base + d->Name), "user32.dll")) continue;
        if (!d->OriginalFirstThunk) continue;
        IMAGE_THUNK_DATA *names = (IMAGE_THUNK_DATA *)(base + d->OriginalFirstThunk);
        IMAGE_THUNK_DATA *iat = (IMAGE_THUNK_DATA *)(base + d->FirstThunk);
        for (; names->u1.AddressOfData; names++, iat++) {
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal)) continue;
            const char *fn = (const char *)((IMAGE_IMPORT_BY_NAME *)(base + names->u1.AddressOfData))->Name;
            for (int i = 0; i < U_COUNT; i++) {
                if (strcmp(fn, u_names[i])) continue;
                if (!u_real[i]) u_real[i] = (void *)iat->u1.Function;
                DWORD old;
                if (VirtualProtect(&iat->u1.Function, sizeof(void *), PAGE_READWRITE, &old)) {
                    iat->u1.Function = (ULONG_PTR)u_hooks[i];
                    VirtualProtect(&iat->u1.Function, sizeof(void *), old, &old);
                    char mn[MAX_PATH]; GetModuleFileNameA(m, mn, sizeof(mn));
                    logmsg("iat: hooked %s in %s", fn, mn);
                }
            }
        }
    }
}

static void u_report(void)
{
    static LONG last[U_COUNT];
    char b[512]; int n = 0;
    for (int i = 0; i < U_COUNT; i++) {
        LONG c = u_count[i];
        if (c != last[i]) n += snprintf(b + n, sizeof(b) - n, "%s+%ld ", u_names[i], c - last[i]);
        last[i] = c;
    }
    logmsg("user32: %s showcursor=%ld", n ? b : "-", u_showcursor_level);
}

static void iat_patch_all(void)
{
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, 0);
    if (snap == INVALID_HANDLE_VALUE) return;
    MODULEENTRY32 me; me.dwSize = sizeof(me);
    char sysdir[MAX_PATH]; UINT n = GetSystemDirectoryA(sysdir, sizeof(sysdir)); (void)n;
    char windir[MAX_PATH]; GetWindowsDirectoryA(windir, sizeof(windir));
    for (BOOL ok = Module32First(snap, &me); ok; ok = Module32Next(snap, &me)) {
        if (me.hModule == self) continue;
        if (!_strnicmp(me.szExePath, windir, strlen(windir))) continue; /* game modules only */
        iat_patch_module(me.hModule);
    }
    CloseHandle(snap);
}


/* Games that read XInput themselves (Double Agent's WinDrv): hook XInputGetState in their
 * import tables so a read counts as "the game reads the pad". */
static xget_fn x_real_get[4]; static int x_nreal;
/* test mode: the script also drives the game's own XInput reads (pad 0) */
static DWORD x_scripted(DWORD i, XSTATE *s)
{
    static DWORD pkt;
    if (!s) return ERROR_BAD_ARGUMENTS;
    if (i != 0) return ERROR_DEVICE_NOT_CONNECTED;
    XPAD x; read_pad(&x);
    s->dwPacketNumber = ++pkt; s->Gamepad = x;
    return ERROR_SUCCESS;
}
#define XHOOK(n) static DWORD WINAPI h_XInputGetState##n(DWORD i, XSTATE *s) { note_poll(); return script_path[0] ? x_scripted(i, s) : x_real_get[n](i, s); }
XHOOK(0) XHOOK(1) XHOOK(2) XHOOK(3)

/* Bink: which pre-rendered video is open (videos are where these games want a real key) */
typedef void *(WINAPI *bopen_fn)(const char *, DWORD);
typedef void(WINAPI *bclose_fn)(void *);
static bopen_fn b_real_open; static bclose_fn b_real_close;
#define MAX_BINK 8
static void *b_handle[MAX_BINK]; static int b_skippable[MAX_BINK];
static int video_ignored(const char *name)
{
    /* default: menu backgrounds (menu.bik, mainmenu.bik, ...) are not skippable videos */
    char lname[MAX_PATH], list[256];
    snprintf(lname, sizeof(lname), "%s", name ? name : ""); _strlwr(lname);
    const char *base = strrchr(lname, '\\'); if (!base) base = strrchr(lname, '/'); base = base ? base + 1 : lname;
    snprintf(list, sizeof(list), "%s", b_ignore_cfg[0] == '\x01' ? "menu" : b_ignore_cfg); _strlwr(list);
    for (char *t = strtok(list, ","); t; t = strtok(NULL, ",")) { trim(t); if (*t && strstr(base, t)) return 1; }
    return 0;
}
static void *WINAPI h_BinkOpen(const char *name, DWORD flags)
{
    void *h = b_real_open(name, flags);
    if (flags & 0x00800000) name = NULL;    /* BINKFILEHANDLE: "name" is a file handle */
    int sk = h && !video_ignored(name);
    if (h) {
        EnterCriticalSection(&lock);
        for (int i = 0; i < MAX_BINK; i++) if (!b_handle[i]) { b_handle[i] = h; b_skippable[i] = sk; if (sk) InterlockedIncrement(&g_video_skippable); break; }
        LeaveCriticalSection(&lock);
    }
    logmsg("BinkOpen %s -> %p (%s)", name ? name : "?", h, sk ? "skippable" : "ignored");
    return h;
}
static void WINAPI h_BinkClose(void *h)
{
    EnterCriticalSection(&lock);
    for (int i = 0; i < MAX_BINK; i++) if (h && b_handle[i] == h) { if (b_skippable[i]) InterlockedDecrement(&g_video_skippable); b_handle[i] = NULL; }
    LeaveCriticalSection(&lock);
    logmsg("BinkClose %p", h);
    b_real_close(h);
}

static void bink_iat_patch_module(HMODULE m, IMAGE_IMPORT_DESCRIPTOR *d, BYTE *base)
{
    IMAGE_THUNK_DATA *names = (IMAGE_THUNK_DATA *)(base + d->OriginalFirstThunk);
    IMAGE_THUNK_DATA *iat = (IMAGE_THUNK_DATA *)(base + d->FirstThunk);
    for (; names->u1.AddressOfData; names++, iat++) {
        if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal)) continue;
        const char *fn = (const char *)((IMAGE_IMPORT_BY_NAME *)(base + names->u1.AddressOfData))->Name;
        void *hook = NULL;
        if (!strcmp(fn, "_BinkOpen@8")) { if ((void *)iat->u1.Function != (void *)h_BinkOpen) { if (!b_real_open) b_real_open = (bopen_fn)iat->u1.Function; hook = h_BinkOpen; } }
        else if (!strcmp(fn, "_BinkClose@4")) { if ((void *)iat->u1.Function != (void *)h_BinkClose) { if (!b_real_close) b_real_close = (bclose_fn)iat->u1.Function; hook = h_BinkClose; } }
        if (!hook) continue;
        DWORD old;
        if (VirtualProtect(&iat->u1.Function, sizeof(void *), PAGE_READWRITE, &old)) {
            iat->u1.Function = (ULONG_PTR)hook;
            VirtualProtect(&iat->u1.Function, sizeof(void *), old, &old);
            char mn[MAX_PATH]; GetModuleFileNameA(m, mn, sizeof(mn));
            logmsg("iat: watching %s in %s", fn, mn);
        }
    }
}
static void *x_hooks[4] = {h_XInputGetState0, h_XInputGetState1, h_XInputGetState2, h_XInputGetState3};

static void xinput_iat_patch_module(HMODULE m)
{
    BYTE *base = (BYTE *)m;
    IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return;
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(base + dos->e_lfanew);
    IMAGE_DATA_DIRECTORY *dir = &nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir->VirtualAddress) return;
    for (IMAGE_IMPORT_DESCRIPTOR *d = (IMAGE_IMPORT_DESCRIPTOR *)(base + dir->VirtualAddress); d->Name; d++) {
        if (!d->OriginalFirstThunk) continue;
        if (!_strnicmp((char *)(base + d->Name), "binkw32", 7)) { bink_iat_patch_module(m, d, base); continue; }
        if (_strnicmp((char *)(base + d->Name), "xinput", 6)) continue;
        IMAGE_THUNK_DATA *names = (IMAGE_THUNK_DATA *)(base + d->OriginalFirstThunk);
        IMAGE_THUNK_DATA *iat = (IMAGE_THUNK_DATA *)(base + d->FirstThunk);
        for (; names->u1.AddressOfData; names++, iat++) {
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal)) continue;
            const char *fn = (const char *)((IMAGE_IMPORT_BY_NAME *)(base + names->u1.AddressOfData))->Name;
            if (strcmp(fn, "XInputGetState")) continue;
            void *cur = (void *)iat->u1.Function; int slot = -1;
            for (int i = 0; i < 4; i++) if (cur == x_hooks[i]) slot = -2;
            if (slot == -2) continue;               /* already ours */
            for (int i = 0; i < x_nreal; i++) if (x_real_get[i] == (xget_fn)cur) slot = i;
            if (slot < 0) { if (x_nreal == 4) continue; slot = x_nreal; x_real_get[x_nreal++] = (xget_fn)cur; }
            DWORD old;
            if (VirtualProtect(&iat->u1.Function, sizeof(void *), PAGE_READWRITE, &old)) {
                iat->u1.Function = (ULONG_PTR)x_hooks[slot];
                VirtualProtect(&iat->u1.Function, sizeof(void *), old, &old);
                char mn[MAX_PATH]; GetModuleFileNameA(m, mn, sizeof(mn));
                logmsg("iat: watching XInputGetState (%s) in %s", (char *)(base + d->Name), mn);
            }
        }
    }
}

static void xinput_iat_patch_all(void)
{
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, 0);
    if (snap == INVALID_HANDLE_VALUE) return;
    MODULEENTRY32 me; me.dwSize = sizeof(me);
    char windir[MAX_PATH]; GetWindowsDirectoryA(windir, sizeof(windir));
    for (BOOL ok = Module32First(snap, &me); ok; ok = Module32Next(snap, &me)) {
        if (me.hModule == self) continue;
        if (!_strnicmp(me.szExePath, windir, strlen(windir))) continue;
        xinput_iat_patch_module(me.hModule);
    }
    CloseHandle(snap);
}

static void init_once(void)
{
    static LONG done;
    if (InterlockedExchange(&done, 1)) return;
    char p[MAX_PATH]; GetModuleFileNameA(self, p, sizeof(p));
    char *s = strrchr(p, '\\'); if (s) s[1] = 0; else p[0] = 0;
    snprintf(base_dir, sizeof(base_dir), "%s", p);
    config_load(); build_objects(); xinput_load(); script_load();
    if (cfg.spy & 2) iat_patch_all();
    xinput_iat_patch_all();
    modifiers_init();
    if (cfg.nkeys || cfg.park_cursor || cfg.nidle) key_thread = CreateThread(NULL, 0, key_thread_proc, NULL, 0, NULL);
}

HRESULT WINAPI DirectInput8Create(HINSTANCE inst, DWORD ver, REFIID riid, LPVOID *out, LPUNKNOWN outer)
{
    init_once();
    if (!out) return DIERR_INVALIDPARAM;
    if (!real_create) {
        WCHAR path[MAX_PATH]; UINT n = GetSystemDirectoryW(path, MAX_PATH - 16);
        lstrcpyW(path + n, L"\\dinput8.dll");
        HMODULE m = LoadLibraryW(path);
        if (m) real_create = (create_fn)GetProcAddress(m, "DirectInput8Create");
        logmsg("system dinput8 %p create=%p", m, real_create);
        if (!real_create) return E_FAIL;
    }
    void *real = NULL;
    HRESULT hr = real_create(inst, ver, riid, &real, outer);
    int wide = IsEqualGUID(riid, &IID_IDirectInput8W);
    logmsg("DirectInput8Create ver=%lx %s hr=%lx", ver, wide ? "W" : IsEqualGUID(riid, &IID_IDirectInput8A) ? "A" : "?", hr);
    if (FAILED(hr) || !real || outer || (!wide && !IsEqualGUID(riid, &IID_IDirectInput8A))) { *out = real; return hr; }
    wrap_di *w = HeapAlloc(GetProcessHeap(), 0, sizeof(*w));
    if (!w) { ((IUnknown *)real)->lpVtbl->Release(real); return E_OUTOFMEMORY; }
    w->vtbl = wide ? (const void *)vt_di_w : (const void *)vt_di_a; w->real = real; w->ref = 1; w->wide = wide;
    *out = w;
    return hr;
}

HRESULT WINAPI DllCanUnloadNow(void) { return S_FALSE; }
HRESULT WINAPI DllGetClassObject(REFCLSID c, REFIID i, LPVOID *o) { (void)c; (void)i; if (o) *o = NULL; return CLASS_E_CLASSNOTAVAILABLE; }
HRESULT WINAPI DllRegisterServer(void) { return S_OK; }
HRESULT WINAPI DllUnregisterServer(void) { return S_OK; }

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID r)
{
    (void)r;
    if (reason == DLL_PROCESS_ATTACH) { self = h; InitializeCriticalSection(&lock); DisableThreadLibraryCalls(h); }
    else if (reason == DLL_PROCESS_DETACH) { key_thread_stop = 1; }
    return TRUE;
}
