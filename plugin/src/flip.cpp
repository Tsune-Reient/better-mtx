#include "flip.h"

#include <windows.h>
#include <d3d9.h>

#include "log.h"
#include "surface.h"

namespace {
bool g_on = false;
// {5B1B7C0E-3A1D-4C57-9D0B-6D2F2A7E41B6}: a texture's twin hangs on it as private data, so it goes when the texture goes
const GUID kTwin = {0x5b1b7c0e, 0x3a1d, 0x4c57, {0x9d, 0x0b, 0x6d, 0x2f, 0x2a, 0x7e, 0x41, 0xb6}};

using Tex_t = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*, UINT, UINT, UINT, DWORD, D3DFORMAT, D3DPOOL, IDirect3DTexture9**, HANDLE*);
using Vol_t = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*, UINT, UINT, UINT, UINT, DWORD, D3DFORMAT, D3DPOOL, IDirect3DVolumeTexture9**, HANDLE*);
using Cube_t = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*, UINT, UINT, DWORD, D3DFORMAT, D3DPOOL, IDirect3DCubeTexture9**, HANDLE*);
using Vb_t = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*, UINT, DWORD, DWORD, D3DPOOL, IDirect3DVertexBuffer9**, HANDLE*);
using Ib_t = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*, UINT, DWORD, D3DFORMAT, D3DPOOL, IDirect3DIndexBuffer9**, HANDLE*);
using Lock_t = HRESULT(STDMETHODCALLTYPE*)(IDirect3DTexture9*, UINT, D3DLOCKED_RECT*, const RECT*, DWORD);
using Unlock_t = HRESULT(STDMETHODCALLTYPE*)(IDirect3DTexture9*, UINT);
Tex_t g_tex = nullptr; Vol_t g_vol = nullptr; Cube_t g_cube = nullptr; Vb_t g_vb = nullptr; Ib_t g_ib = nullptr;
Lock_t g_lock = nullptr; Unlock_t g_unlock = nullptr;
int g_said = 0;

void Patch(void* obj, int slot, void* fn, void** orig) {
    void** vt = *(void***)obj;
    if (vt[slot] == fn) return;
    if (!*orig) *orig = vt[slot];
    DWORD old;
    VirtualProtect(&vt[slot], sizeof(void*), PAGE_READWRITE, &old);
    vt[slot] = fn;
    VirtualProtect(&vt[slot], sizeof(void*), old, &old);
}
IDirect3DTexture9* Twin(IDirect3DTexture9* t) {   // (with a reference)
    IDirect3DTexture9* s = nullptr;
    DWORD n = sizeof s;
    return SUCCEEDED(t->GetPrivateData(kTwin, &s, &n)) ? s : nullptr;
}
// what the last lock was for: reading needs no copy (one thread, one texture at a time; anything else copies)
IDirect3DTexture9* g_reading = nullptr;

HRESULT STDMETHODCALLTYPE LockHook(IDirect3DTexture9* t, UINT level, D3DLOCKED_RECT* r, const RECT* part, DWORD flags) {
    if (!(flags & D3DLOCK_READONLY)) SurfaceTextureChanged(t);
    IDirect3DTexture9* s = Twin(t);
    if (!s) return g_lock(t, level, r, part, flags);
    const HRESULT hr = g_lock(s, level, r, part, flags & ~(DWORD)(D3DLOCK_DISCARD | D3DLOCK_NOOVERWRITE));
    g_reading = SUCCEEDED(hr) && (flags & D3DLOCK_READONLY) ? t : nullptr;
    s->Release();
    return hr;
}
HRESULT STDMETHODCALLTYPE UnlockHook(IDirect3DTexture9* t, UINT level) {
    IDirect3DTexture9* s = Twin(t);
    if (!s) return g_unlock(t, level);
    const HRESULT hr = g_unlock(s, level);
    if (g_reading == t) g_reading = nullptr;
    else if (SUCCEEDED(hr)) {
        IDirect3DDevice9* d = nullptr;
        if (SUCCEEDED(t->GetDevice(&d)) && d) {
            // size by size: UpdateTexture only sees changes to the largest one (the wheels were gone and far boxes black)
            IDirect3DSurface9 *from = nullptr, *to = nullptr;
            HRESULT up = s->GetSurfaceLevel(level, &from);
            if (SUCCEEDED(up)) up = t->GetSurfaceLevel(level, &to);
            if (SUCCEEDED(up)) up = d->UpdateSurface(from, nullptr, to, nullptr);
            if (from) from->Release();
            if (to) to->Release();
            if (FAILED(up) && g_said < 10) { ++g_said; Log("flip: a texture didn't reach the card (0x%08lX)", (unsigned long)up); }
            d->Release();
        }
    }
    s->Release();
    return hr;
}
HRESULT STDMETHODCALLTYPE TexHook(IDirect3DDevice9* d, UINT w, UINT h, UINT levels, DWORD usage, D3DFORMAT f, D3DPOOL pool, IDirect3DTexture9** out, HANDLE* sh) {
    if (pool != D3DPOOL_MANAGED) return g_tex(d, w, h, levels, usage, f, pool, out, sh);
    HRESULT hr = g_tex(d, w, h, levels, usage, f, D3DPOOL_DEFAULT, out, sh);
    if (FAILED(hr)) { if (g_said < 10) { ++g_said; Log("flip: no %ux%u texture (0x%08lX)", w, h, (unsigned long)hr); } return hr; }
    IDirect3DTexture9* s = nullptr;
    hr = g_tex(d, w, h, usage & D3DUSAGE_AUTOGENMIPMAP ? 1 : (*out)->GetLevelCount(), 0, f, D3DPOOL_SYSTEMMEM, &s, nullptr);
    if (SUCCEEDED(hr)) { hr = (*out)->SetPrivateData(kTwin, s, sizeof(IUnknown*), D3DSPD_IUNKNOWN); s->Release(); }
    if (FAILED(hr)) { (*out)->Release(); *out = nullptr; return hr; }
    Patch(*out, 19, (void*)&LockHook, (void**)&g_lock);
    Patch(*out, 20, (void*)&UnlockHook, (void**)&g_unlock);
    return hr;
}
void Odd(const char* what) { if (g_said < 10) { ++g_said; Log("flip: a managed %s, written in place", what); } }
HRESULT STDMETHODCALLTYPE VolHook(IDirect3DDevice9* d, UINT w, UINT h, UINT z, UINT levels, DWORD usage, D3DFORMAT f, D3DPOOL pool, IDirect3DVolumeTexture9** out, HANDLE* sh) {
    if (pool == D3DPOOL_MANAGED) { pool = D3DPOOL_DEFAULT; usage |= D3DUSAGE_DYNAMIC; Odd("volume texture"); }
    return g_vol(d, w, h, z, levels, usage, f, pool, out, sh);
}
HRESULT STDMETHODCALLTYPE CubeHook(IDirect3DDevice9* d, UINT e, UINT levels, DWORD usage, D3DFORMAT f, D3DPOOL pool, IDirect3DCubeTexture9** out, HANDLE* sh) {
    if (pool == D3DPOOL_MANAGED) { pool = D3DPOOL_DEFAULT; usage |= D3DUSAGE_DYNAMIC; Odd("cube texture"); }
    return g_cube(d, e, levels, usage, f, pool, out, sh);
}
HRESULT STDMETHODCALLTYPE VbHook(IDirect3DDevice9* d, UINT n, DWORD usage, DWORD fvf, D3DPOOL pool, IDirect3DVertexBuffer9** out, HANDLE* sh) {
    return g_vb(d, n, usage, fvf, pool == D3DPOOL_MANAGED ? D3DPOOL_DEFAULT : pool, out, sh);
}
HRESULT STDMETHODCALLTYPE IbHook(IDirect3DDevice9* d, UINT n, DWORD usage, D3DFORMAT f, D3DPOOL pool, IDirect3DIndexBuffer9** out, HANDLE* sh) {
    return g_ib(d, n, usage, f, pool == D3DPOOL_MANAGED ? D3DPOOL_DEFAULT : pool, out, sh);
}
}  // namespace

IDirect3D9* FlipCreate9(unsigned sdk) {
    using Ex_t = HRESULT(WINAPI*)(UINT, IDirect3D9Ex**);
    HMODULE m = GetModuleHandleA("d3d9.dll");
    auto make = m ? (Ex_t)GetProcAddress(m, "Direct3DCreate9Ex") : nullptr;
    IDirect3D9Ex* e = nullptr;
    if (!make || FAILED(make(sdk, &e)) || !e) return nullptr;
    g_on = true;
    return e;
}
bool FlipOn() { return g_on; }
void FlipFailed() { g_on = false; }
void FlipInstall(IDirect3DDevice9* dev) {
    Patch(dev, 23, (void*)&TexHook, (void**)&g_tex);
    Patch(dev, 24, (void*)&VolHook, (void**)&g_vol);
    Patch(dev, 25, (void*)&CubeHook, (void**)&g_cube);
    Patch(dev, 26, (void*)&VbHook, (void**)&g_vb);
    Patch(dev, 27, (void*)&IbHook, (void**)&g_ib);
}
