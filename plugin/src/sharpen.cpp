// Supersampling's shrink and [Display] Sharpening. From Tsune-Reient's MTXSupersampling plugin (pull request #2), built in 2026-12-30.
//  * The game draws larger than the window (display.cpp) and Present shrinks it, reading 2 x 2 pixels for each one shown: from 3x on it misses most of
//    them. So the picture is halved first where it is more than twice the window's size.
//  * Sharpening (PS_Sharpen): each pixel against its four neighbours at the window's size, less where the contrast is high already (text outlines).
//    Without supersampling too (user 2026-12-30: "the two new options neither works": it was locked at Off then).
//  * The result goes back over the whole back buffer in blocks (POINT): Present's shrink then gives exactly those pixels, flip or not.
#include "sharpen.h"

#include <windows.h>

#include <algorithm>
#include <cmath>

#include "config.h"
#include "log.h"
#include "photo_fx.h"
#include "shaders/photo_shaders.h"

namespace {

template <class T> void Drop(T*& p) { if (p) { p->Release(); p = nullptr; } }

struct Pass {
    IDirect3DPixelShader9* shader = nullptr;
    IDirect3DStateBlock9* state = nullptr;
    IDirect3DTexture9* texture = nullptr;      // the shrunk picture
    IDirect3DSurface9 *input = nullptr, *output = nullptr, *half = nullptr, *resolve = nullptr;
    UINT w = 0, h = 0;
    bool ready = false;

    void Release() {
        Drop(shader); Drop(state); Drop(input); Drop(texture); Drop(output); Drop(half); Drop(resolve);
        w = h = 0;
        ready = false;
    }
    bool Init(IDirect3DDevice9* d, const D3DSURFACE_DESC& bb) {
        auto target = [&](UINT x, UINT y, IDirect3DSurface9** s) { return SUCCEEDED(d->CreateRenderTarget(x, y, bb.Format, D3DMULTISAMPLE_NONE, 0, FALSE, s, nullptr)); };
        if (FAILED(d->CreatePixelShader((const DWORD*)kPsSharpen, &shader)) || FAILED(d->CreateStateBlock(D3DSBT_ALL, &state)) ||
            FAILED(d->CreateTexture(w, h, 1, D3DUSAGE_RENDERTARGET, bb.Format, D3DPOOL_DEFAULT, &texture, nullptr)) ||
            FAILED(texture->GetSurfaceLevel(0, &input))) return false;
        // with the game's own anti-aliasing the back buffer can't be copied into, only drawn on
        if (bb.MultiSampleType != D3DMULTISAMPLE_NONE ? !target(bb.Width, bb.Height, &resolve) : !target(w, h, &output)) return false;
        return bb.Width <= 2 * w || target(2 * w, 2 * h, &half);
    }
    bool Draw(IDirect3DDevice9* d, UINT tw, UINT th) {
        struct V { float x, y, z, rhw, u, v; };
        const float x = tw - 0.5f, y = th - 0.5f;
        const V quad[] = {{-0.5f, -0.5f, 0, 1, 0, 0}, {x, -0.5f, 0, 1, 1, 0}, {-0.5f, y, 0, 1, 0, 1}, {x, y, 0, 1, 1, 1}};
        const float c[] = {1.0f / w, 1.0f / h, std::clamp(g_cfg.sharpening, 0, 10) * 0.15f, 0};
        for (D3DRENDERSTATETYPE s : {D3DRS_ZENABLE, D3DRS_STENCILENABLE, D3DRS_ALPHABLENDENABLE, D3DRS_ALPHATESTENABLE, D3DRS_FOGENABLE,
                                     D3DRS_SCISSORTESTENABLE, D3DRS_SRGBWRITEENABLE, D3DRS_CLIPPLANEENABLE}) d->SetRenderState(s, FALSE);
        d->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
        d->SetRenderState(D3DRS_COLORWRITEENABLE, 15);
        d->SetRenderState(D3DRS_FILLMODE, D3DFILL_SOLID);
        d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
        d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
        d->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
        d->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_POINT);
        d->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
        d->SetSamplerState(0, D3DSAMP_SRGBTEXTURE, FALSE);
        return SUCCEEDED(d->SetVertexShader(nullptr)) && SUCCEEDED(d->SetFVF(D3DFVF_XYZRHW | D3DFVF_TEX1)) && SUCCEEDED(d->SetTexture(0, texture)) &&
               SUCCEEDED(d->SetPixelShader(shader)) && SUCCEEDED(d->SetPixelShaderConstantF(0, c, 1)) &&
               SUCCEEDED(d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, quad, sizeof(V)));
    }
} g_pass;

void Run(IDirect3DDevice9* d, IDirect3DSurface9* back, const D3DSURFACE_DESC& bb) {
    Pass& p = g_pass;
    IDirect3DSurface9* src = back;
    if (p.resolve) {
        if (FAILED(d->StretchRect(src, nullptr, p.resolve, nullptr, D3DTEXF_NONE))) return;
        src = p.resolve;
    }
    if (p.half) {
        if (FAILED(d->StretchRect(src, nullptr, p.half, nullptr, D3DTEXF_LINEAR))) return;
        src = p.half;
    }
    if (FAILED(d->StretchRect(src, nullptr, p.input, nullptr, D3DTEXF_LINEAR))) return;
    IDirect3DSurface9 *rt = nullptr, *depth = nullptr;
    if (FAILED(d->GetRenderTarget(0, &rt)) || !rt) return;
    d->GetDepthStencilSurface(&depth);
    SbCapture(p.state);
    d->SetDepthStencilSurface(nullptr);
    bool drawn = false;
    if (SUCCEEDED(d->SetRenderTarget(0, p.output ? p.output : back)) && SUCCEEDED(d->BeginScene())) {
        drawn = p.output ? p.Draw(d, p.w, p.h) : p.Draw(d, bb.Width, bb.Height);
        if (FAILED(d->EndScene())) drawn = false;
    }
    d->SetRenderTarget(0, rt);
    d->SetDepthStencilSurface(depth);
    SbApply(p.state);
    Drop(rt);
    Drop(depth);
    if (drawn && p.output) d->StretchRect(p.output, nullptr, back, nullptr, D3DTEXF_POINT);
}

}  // namespace

void SharpenRelease() { g_pass.Release(); }

void SharpenFrame(IDirect3DDevice9* d, HWND window) {
    RECT c;
    if (!window || !GetClientRect(window, &c) || c.right <= 0 || c.bottom <= 0) return;
    IDirect3DSurface9* back = nullptr;
    if (FAILED(d->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back)) || !back) return;
    D3DSURFACE_DESC bb{};
    if (SUCCEEDED(back->GetDesc(&bb)) && bb.Width && bb.Height) {
        const double k = std::min({1.0, (double)c.right / bb.Width, (double)c.bottom / bb.Height});   // (a window larger than the picture: at the picture's size)
        const UINT w = (UINT)std::lround(bb.Width * k), h = (UINT)std::lround(bb.Height * k);
        if (w && h && (g_cfg.sharpening > 0 || bb.Width > 2 * w)) {
            if (w != g_pass.w || h != g_pass.h) {
                g_pass.Release();
                g_pass.w = w; g_pass.h = h;
                g_pass.ready = g_pass.Init(d, bb);
                Log("sharpen: %ux%u to %ux%u%s", bb.Width, bb.Height, w, h, g_pass.ready ? "" : ": not to be had, shown as it is");
            }
            if (g_pass.ready) Run(d, back, bb);
        }
    }
    back->Release();
}
