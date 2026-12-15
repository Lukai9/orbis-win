#define DIRECTINPUT_VERSION 0x0800
#include <dinput.h>
/* =================================================== 4. fake XInput pad */
/* {028E045E-0000-0000-0000-504944564944} = standard PIDVID product guid */
static const GUID FAKE_PRODUCT  = {0x028E045E, 0, 0, {0, 0, 'P', 'I', 'D', 'V', 'I', 'D'}};
static const GUID FAKE_INSTANCE = {0x5c0a7e01, 0x9d3b, 0x4c6e, {0x8a, 0x11, 0x36, 0x0c, 0x0f, 0x1c, 0x70, 0x01}};
#define FAKE_DEVTYPE (DI8DEVTYPE_GAMEPAD | (DI8DEVTYPEGAMEPAD_STANDARD << 8) | DIDEVTYPE_HID)
#define FAKE_NAME "Controller (XBOX 360 For Windows)"


typedef struct { void **vtbl; LONG ref; BOOL wide; LONG rmin, rmax; } FakeDev;

static void fill_instance(void *p, BOOL wide)
{
    if (wide) {
        DIDEVICEINSTANCEW *i = p; DWORD sz = i->dwSize;
        memset(i, 0, sz); i->dwSize = sz;
        i->guidInstance = FAKE_INSTANCE; i->guidProduct = FAKE_PRODUCT; i->dwDevType = FAKE_DEVTYPE;
        MultiByteToWideChar(CP_ACP, 0, FAKE_NAME, -1, i->tszInstanceName, MAX_PATH);
        MultiByteToWideChar(CP_ACP, 0, FAKE_NAME, -1, i->tszProductName, MAX_PATH);
        if (sz >= sizeof(DIDEVICEINSTANCEW)) { i->wUsagePage = 1; i->wUsage = 5; }
    } else {
        DIDEVICEINSTANCEA *i = p; DWORD sz = i->dwSize;
        memset(i, 0, sz); i->dwSize = sz;
        i->guidInstance = FAKE_INSTANCE; i->guidProduct = FAKE_PRODUCT; i->dwDevType = FAKE_DEVTYPE;
        lstrcpynA(i->tszInstanceName, FAKE_NAME, MAX_PATH);
        lstrcpynA(i->tszProductName, FAKE_NAME, MAX_PATH);
        if (sz >= sizeof(DIDEVICEINSTANCEA)) { i->wUsagePage = 1; i->wUsage = 5; }
    }
}

#define FD ((FakeDev *)This)
static HRESULT WINAPI d_QI(void *This, REFIID r, void **o)
{
    if (IsEqualGUID(r, &IID_IUnknown) || IsEqualGUID(r, &IID_IDirectInputDevice8A) || IsEqualGUID(r, &IID_IDirectInputDevice8W)) {
        *o = This; InterlockedIncrement(&FD->ref); return S_OK;
    }
    *o = NULL; return E_NOINTERFACE;
}
static ULONG WINAPI d_AddRef(void *This) { return InterlockedIncrement(&FD->ref); }
static ULONG WINAPI d_Release(void *This)
{
    LONG r = InterlockedDecrement(&FD->ref);
    if (!r) HeapFree(GetProcessHeap(), 0, This);
    return r;
}
static HRESULT WINAPI d_GetCapabilities(void *This, DIDEVCAPS *c)
{
    DWORD sz = c->dwSize; memset(c, 0, sz); c->dwSize = sz;
    c->dwFlags = DIDC_ATTACHED | DIDC_EMULATED;
    c->dwDevType = FAKE_DEVTYPE; c->dwAxes = 6; c->dwButtons = 10; c->dwPOVs = 1;
    return DI_OK;
}
static HRESULT WINAPI d_EnumObjects(void *This, void *cb, void *ref, DWORD f) { return DI_OK; }
static HRESULT WINAPI d_GetProperty(void *This, REFGUID g, DIPROPHEADER *h)
{
    if (g == DIPROP_VIDPID) { ((DIPROPDWORD *)h)->dwData = 0x028E045E; return DI_OK; }
    if (g == DIPROP_RANGE)  { ((DIPROPRANGE *)h)->lMin = FD->rmin; ((DIPROPRANGE *)h)->lMax = FD->rmax; return DI_OK; }
    if (g == DIPROP_DEADZONE)   { ((DIPROPDWORD *)h)->dwData = 0; return DI_OK; }
    if (g == DIPROP_SATURATION) { ((DIPROPDWORD *)h)->dwData = 10000; return DI_OK; }
    return DIERR_UNSUPPORTED;
}
static HRESULT WINAPI d_SetProperty(void *This, REFGUID g, const DIPROPHEADER *h)
{
    if (g == DIPROP_RANGE) { FD->rmin = ((const DIPROPRANGE *)h)->lMin; FD->rmax = ((const DIPROPRANGE *)h)->lMax; }
    return DI_OK;
}
static HRESULT WINAPI d_Acquire(void *This) { return DI_OK; }
static HRESULT WINAPI d_Unacquire(void *This) { return DI_OK; }
static HRESULT WINAPI d_GetDeviceState(void *This, DWORD n, void *p)
{
    /* neutral state (centered axes, POV released); real input comes via XInput */
    LONG mid = FD->rmin + (FD->rmax - FD->rmin) / 2;
    memset(p, 0, n);
    if (n >= sizeof(DIJOYSTATE)) {
        DIJOYSTATE *s = p; int i;
        s->lX = s->lY = s->lZ = s->lRx = s->lRy = s->lRz = mid;
        for (i = 0; i < 4; i++) s->rgdwPOV[i] = 0xFFFFFFFF;
    }
    return DI_OK;
}
static HRESULT WINAPI d_GetDeviceData(void *This, DWORD sz, void *d, DWORD *n, DWORD f) { if (n) *n = 0; return DI_OK; }
static HRESULT WINAPI d_SetDataFormat(void *This, const DIDATAFORMAT *f) { return DI_OK; }
static HRESULT WINAPI d_SetEventNotification(void *This, HANDLE e) { return DI_OK; }
static HRESULT WINAPI d_SetCooperativeLevel(void *This, HWND w, DWORD f) { return DI_OK; }
static HRESULT WINAPI d_GetObjectInfo(void *This, void *o, DWORD a, DWORD b) { return DIERR_OBJECTNOTFOUND; }
static HRESULT WINAPI d_GetDeviceInfo(void *This, void *i) { fill_instance(i, FD->wide); return DI_OK; }
static HRESULT WINAPI d_RunControlPanel(void *This, HWND w, DWORD f) { return DI_OK; }
static HRESULT WINAPI d_Initialize(void *This, HINSTANCE h, DWORD v, REFGUID g) { return DI_OK; }
static HRESULT WINAPI d_CreateEffect(void *This, REFGUID g, const void *e, void **o, void *u) { if (o) *o = NULL; return DIERR_UNSUPPORTED; }
static HRESULT WINAPI d_EnumEffects(void *This, void *cb, void *r, DWORD t) { return DI_OK; }
static HRESULT WINAPI d_GetEffectInfo(void *This, void *i, REFGUID g) { return DIERR_UNSUPPORTED; }
static HRESULT WINAPI d_GetFFState(void *This, DWORD *o) { return DIERR_UNSUPPORTED; }
static HRESULT WINAPI d_SendFFCommand(void *This, DWORD c) { return DIERR_UNSUPPORTED; }
static HRESULT WINAPI d_EnumCreatedEffects(void *This, void *cb, void *r, DWORD f) { return DI_OK; }
static HRESULT WINAPI d_Escape(void *This, void *e) { return DIERR_UNSUPPORTED; }
static HRESULT WINAPI d_Poll(void *This) { return DI_OK; }
static HRESULT WINAPI d_SendDeviceData(void *This, DWORD sz, const void *d, DWORD *n, DWORD f) { return DI_OK; }
static HRESULT WINAPI d_EnumEffectsInFile(void *This, const void *f, void *cb, void *r, DWORD fl) { return DI_OK; }
static HRESULT WINAPI d_WriteEffectToFile(void *This, const void *f, DWORD n, void *e, DWORD fl) { return DIERR_UNSUPPORTED; }
static HRESULT WINAPI d_BuildActionMap(void *This, void *a, const void *u, DWORD f) { return DIERR_UNSUPPORTED; }
static HRESULT WINAPI d_SetActionMap(void *This, void *a, const void *u, DWORD f) { return DIERR_UNSUPPORTED; }
static HRESULT WINAPI d_GetImageInfo(void *This, void *i) { return DIERR_UNSUPPORTED; }

static void *dev_vtbl[] = {
    d_QI, d_AddRef, d_Release, d_GetCapabilities, d_EnumObjects, d_GetProperty, d_SetProperty,
    d_Acquire, d_Unacquire, d_GetDeviceState, d_GetDeviceData, d_SetDataFormat, d_SetEventNotification,
    d_SetCooperativeLevel, d_GetObjectInfo, d_GetDeviceInfo, d_RunControlPanel, d_Initialize,
    d_CreateEffect, d_EnumEffects, d_GetEffectInfo, d_GetFFState, d_SendFFCommand, d_EnumCreatedEffects,
    d_Escape, d_Poll, d_SendDeviceData, d_EnumEffectsInFile, d_WriteEffectToFile, d_BuildActionMap,
    d_SetActionMap, d_GetImageInfo,
};

/* IDirectInput8A/W wrapper (same vtable layout), forwards to Wine's dinput8 */
typedef struct { void **vtbl; LONG ref; BOOL wide; IUnknown *real; } Wrap;
#define W ((Wrap *)This)
#define RV(i) (((void ***)W->real)[0][i])

static HRESULT WINAPI w_QI(void *This, REFIID r, void **o)
{
    if (IsEqualGUID(r, &IID_IUnknown) || IsEqualGUID(r, &IID_IDirectInput8A) || IsEqualGUID(r, &IID_IDirectInput8W)) {
        *o = This; InterlockedIncrement(&W->ref); return S_OK;
    }
    return ((HRESULT (WINAPI *)(void *, REFIID, void **))RV(0))(W->real, r, o);
}
static ULONG WINAPI w_AddRef(void *This) { return InterlockedIncrement(&W->ref); }
static ULONG WINAPI w_Release(void *This)
{
    LONG r = InterlockedDecrement(&W->ref);
    if (!r) { W->real->lpVtbl->Release(W->real); HeapFree(GetProcessHeap(), 0, This); }
    return r;
}
static HRESULT WINAPI w_CreateDevice(void *This, REFGUID g, void **o, void *outer)
{
    if (IsEqualGUID(g, &FAKE_INSTANCE) || IsEqualGUID(g, &FAKE_PRODUCT)) {
        FakeDev *d = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*d));
        d->vtbl = dev_vtbl; d->ref = 1; d->wide = W->wide; d->rmin = 0; d->rmax = 65535;
        *o = d;
        return DI_OK;
    }
    return ((HRESULT (WINAPI *)(void *, REFGUID, void **, void *))RV(3))(W->real, g, o, outer);
}
static HRESULT WINAPI w_EnumDevices(void *This, DWORD type, void *cb, void *ref, DWORD flags)
{
    DWORD cls = type & 0xff;
    if (cls == DI8DEVCLASS_ALL || cls == DI8DEVCLASS_GAMECTRL || cls == DI8DEVTYPE_GAMEPAD) {
        union { DIDEVICEINSTANCEA a; DIDEVICEINSTANCEW w; } inst;
        if (W->wide) inst.w.dwSize = sizeof(DIDEVICEINSTANCEW); else inst.a.dwSize = sizeof(DIDEVICEINSTANCEA);
        fill_instance(&inst, W->wide);
        if (((BOOL (CALLBACK *)(void *, void *))cb)(&inst, ref) == DIENUM_STOP) return DI_OK;
    }
    return ((HRESULT (WINAPI *)(void *, DWORD, void *, void *, DWORD))RV(4))(W->real, type, cb, ref, flags);
}
static HRESULT WINAPI w_GetDeviceStatus(void *This, REFGUID g)
{
    if (IsEqualGUID(g, &FAKE_INSTANCE) || IsEqualGUID(g, &FAKE_PRODUCT)) return DI_OK;
    return ((HRESULT (WINAPI *)(void *, REFGUID))RV(5))(W->real, g);
}
static HRESULT WINAPI w_RunControlPanel(void *This, HWND h, DWORD f) { return ((HRESULT (WINAPI *)(void *, HWND, DWORD))RV(6))(W->real, h, f); }
static HRESULT WINAPI w_Initialize(void *This, HINSTANCE h, DWORD v) { return ((HRESULT (WINAPI *)(void *, HINSTANCE, DWORD))RV(7))(W->real, h, v); }
static HRESULT WINAPI w_FindDevice(void *This, REFGUID g, const void *n, GUID *o) { return ((HRESULT (WINAPI *)(void *, REFGUID, const void *, GUID *))RV(8))(W->real, g, n, o); }
static HRESULT WINAPI w_EnumBySem(void *This, const void *u, void *a, void *cb, void *r, DWORD f) { return ((HRESULT (WINAPI *)(void *, const void *, void *, void *, void *, DWORD))RV(9))(W->real, u, a, cb, r, f); }
static HRESULT WINAPI w_ConfigureDevices(void *This, void *cb, void *p, DWORD f, void *r) { return ((HRESULT (WINAPI *)(void *, void *, void *, DWORD, void *))RV(10))(W->real, cb, p, f, r); }

static void *di_vtbl[] = {
    w_QI, w_AddRef, w_Release, w_CreateDevice, w_EnumDevices, w_GetDeviceStatus,
    w_RunControlPanel, w_Initialize, w_FindDevice, w_EnumBySem, w_ConfigureDevices,
};

