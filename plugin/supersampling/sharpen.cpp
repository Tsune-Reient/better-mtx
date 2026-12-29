#include "sharpen.h"
#include <algorithm>
#include <cmath>
#include <d3d9.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

int sharpening = -1;

namespace {
using Microsoft::WRL::ComPtr;
using PresentFn = HRESULT (WINAPI*)(IDirect3DDevice9*, const RECT*, const RECT*, HWND, const RGNDATA*);
using ResetFn = HRESULT (WINAPI*)(IDirect3DDevice9*, D3DPRESENT_PARAMETERS*);
PresentFn present;
ResetFn reset;
IDirect3DDevice9* gameDevice;
HWND gameWindow;

// Attenuate the detail boost at high-contrast boundaries, especially text outlines.
constexpr char source[] = R"(
sampler2D image : register(s0);
float4 params : register(c0);
float4 main(float2 uv : TEXCOORD0) : COLOR0 {
    float4 c = tex2D(image, uv);
    float3 l = tex2D(image, uv - params.xw).rgb;
    float3 r = tex2D(image, uv + params.xw).rgb;
    float3 t = tex2D(image, uv - params.wy).rgb;
    float3 b = tex2D(image, uv + params.wy).rgb;
    float3 low = min(c.rgb, min(min(l,r), min(t,b)));
    float3 high = max(c.rgb, max(max(l,r), max(t,b)));
    float contrast = dot(high - low, float3(0.299, 0.587, 0.114));
    float3 detail = c.rgb - (l+r+t+b) * 0.25;
    float gain = params.z * (1.0 - contrast);
    return float4(saturate(c.rgb + gain * detail), c.a);
})";

struct Pass {
    ComPtr<IDirect3DPixelShader9> shader;
    ComPtr<IDirect3DStateBlock9> state;
    ComPtr<IDirect3DTexture9> texture;
    ComPtr<IDirect3DSurface9> input, output, halfSize, resolve;
    UINT width = 0, height = 0;
    bool ready = false;

    bool Init(IDirect3DDevice9* d, const D3DSURFACE_DESC& bb, UINT w, UINT h) {
        width = w;
        height = h;
        ComPtr<ID3DBlob> code, errors;
        if (FAILED(D3DCompile(source, sizeof(source)-1, nullptr, nullptr, nullptr, "main", "ps_3_0", 0, 0, &code, &errors))) {
            if (errors) OutputDebugStringA(static_cast<const char*>(errors->GetBufferPointer()));
            return false;
        }
        if (FAILED(d->CreatePixelShader(static_cast<DWORD*>(code->GetBufferPointer()), &shader)) ||
            FAILED(d->CreateStateBlock(D3DSBT_ALL, &state)) ||
            FAILED(d->CreateTexture(w, h, 1, D3DUSAGE_RENDERTARGET, bb.Format, D3DPOOL_DEFAULT, &texture, nullptr)) ||
            FAILED(texture->GetSurfaceLevel(0, &input))) return false;
        auto target = [&](UINT x, UINT y, IDirect3DSurface9** surface) {
            return SUCCEEDED(d->CreateRenderTarget(x, y, bb.Format, D3DMULTISAMPLE_NONE, 0, FALSE, surface, nullptr));
        };
        if (bb.MultiSampleType != D3DMULTISAMPLE_NONE) {
            if (!target(bb.Width, bb.Height, &resolve)) return false;
        } else if (!target(w, h, &output)) return false;
        // A single bilinear sample misses most source pixels at 3x and 4x.
        if (bb.Width > 2*w && !target(2*w, 2*h, &halfSize)) return false;
        return true;
    }

    bool Draw(IDirect3DDevice9* d, UINT w, UINT h) {
        struct Vertex { float x, y, z, rhw, u, v; };
        const float x = w - 0.5f, y = h - 0.5f;
        const Vertex quad[] = {{-0.5f,-0.5f,0,1,0,0}, {x,-0.5f,0,1,1,0}, {-0.5f,y,0,1,0,1}, {x,y,0,1,1,1}};
        const float constants[] = {1.f/width, 1.f/height, sharpening * 0.15f, 0};
        for (auto s : {D3DRS_ZENABLE, D3DRS_STENCILENABLE, D3DRS_ALPHABLENDENABLE, D3DRS_ALPHATESTENABLE,
                       D3DRS_FOGENABLE, D3DRS_SCISSORTESTENABLE, D3DRS_SRGBWRITEENABLE, D3DRS_CLIPPLANEENABLE})
            d->SetRenderState(s, FALSE);
        d->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
        d->SetRenderState(D3DRS_COLORWRITEENABLE, 15);
        d->SetRenderState(D3DRS_FILLMODE, D3DFILL_SOLID);
        d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
        d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
        d->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
        d->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_POINT);
        d->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
        d->SetSamplerState(0, D3DSAMP_SRGBTEXTURE, FALSE);
        return SUCCEEDED(d->SetVertexShader(nullptr)) && SUCCEEDED(d->SetFVF(D3DFVF_XYZRHW | D3DFVF_TEX1)) &&
               SUCCEEDED(d->SetTexture(0, texture.Get())) && SUCCEEDED(d->SetPixelShader(shader.Get())) &&
               SUCCEEDED(d->SetPixelShaderConstantF(0, constants, 1)) &&
               SUCCEEDED(d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, quad, sizeof(Vertex)));
    }
};
Pass pass;

void Sharpen(IDirect3DDevice9* d) {
    RECT client;
    ComPtr<IDirect3DSurface9> back;
    D3DSURFACE_DESC bb;
    if (!GetClientRect(gameWindow, &client) || client.right <= 0 || client.bottom <= 0 ||
        FAILED(d->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back)) || FAILED(back->GetDesc(&bb))) return;
    const double ratio = std::min(double(client.right)/bb.Width, double(client.bottom)/bb.Height);
    if (ratio >= 1) return;
    const UINT w = std::lround(bb.Width * ratio), h = std::lround(bb.Height * ratio);
    if (!w || !h) return;
    if (w != pass.width || h != pass.height) {
        pass = {};
        pass.ready = pass.Init(d, bb, w, h);
    }
    if (!pass.ready) return;
    auto src = back.Get();
    if (pass.resolve) {
        if (FAILED(d->StretchRect(src, nullptr, pass.resolve.Get(), nullptr, D3DTEXF_NONE))) return;
        src = pass.resolve.Get();
    }
    if (pass.halfSize) {
        if (FAILED(d->StretchRect(src, nullptr, pass.halfSize.Get(), nullptr, D3DTEXF_LINEAR))) return;
        src = pass.halfSize.Get();
    }
    ComPtr<IDirect3DSurface9> rt, depth;
    if (FAILED(d->StretchRect(src, nullptr, pass.input.Get(), nullptr, D3DTEXF_LINEAR)) ||
        FAILED(d->GetRenderTarget(0, &rt)) || FAILED(pass.state->Capture())) return;
    d->GetDepthStencilSurface(&depth);
    d->SetDepthStencilSurface(nullptr);
    // MSAA surfaces cannot be StretchRect destinations. Sample the reduced texture directly there.
    bool drawn = false;
    if (SUCCEEDED(d->SetRenderTarget(0, pass.output ? pass.output.Get() : back.Get())) && SUCCEEDED(d->BeginScene())) {
        drawn = pass.output ? pass.Draw(d, w, h) : pass.Draw(d, bb.Width, bb.Height);
        if (FAILED(d->EndScene())) drawn = false;
    }
    d->SetRenderTarget(0, rt.Get());
    d->SetDepthStencilSurface(depth.Get());
    pass.state->Apply();
    // BetterMTX flip presents the whole backbuffer, ignoring source rectangles.
    if (drawn && pass.output) d->StretchRect(pass.output.Get(), nullptr, back.Get(), nullptr, D3DTEXF_POINT);
}

HRESULT WINAPI Present(IDirect3DDevice9* d, const RECT* src, const RECT* dst, HWND wnd, const RGNDATA* dirty) {
    if (d == gameDevice && sharpening > 0 && !src && !dst && !wnd) Sharpen(d);
    return present(d, src, dst, wnd, dirty);
}

HRESULT WINAPI Reset(IDirect3DDevice9* d, D3DPRESENT_PARAMETERS* params) {
    if (d == gameDevice) pass = {};
    return reset(d, params);
}
}

void InstallSharpening(IDirect3DDevice9* device, HWND window) {
    gameDevice = device;
    gameWindow = window;
    pass = {};
    auto table = *reinterpret_cast<void***>(device);
    if (table[17] == reinterpret_cast<void*>(&Present)) return;
    reset = reinterpret_cast<ResetFn>(table[16]);
    present = reinterpret_cast<PresentFn>(table[17]);
    const ResetFn resetHook = Reset;
    const PresentFn presentHook = Present;
    WriteBytes(reinterpret_cast<uintptr_t>(&table[16]), &resetHook, sizeof(resetHook));
    WriteBytes(reinterpret_cast<uintptr_t>(&table[17]), &presentHook, sizeof(presentHook));
}
