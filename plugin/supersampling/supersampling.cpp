#include "engine.h"
#include "sharpen.h"
#include <algorithm>
#include <cstring>
#include <d3d9.h>

constexpr unsigned maxBackbuffer = 16384;

constexpr unsigned BackbufferSize(unsigned pixels, unsigned scale, unsigned textureLimit) {
    return std::min(pixels * scale, std::min(maxBackbuffer, textureLimit));
}

static_assert(BackbufferSize(1920, 4, 8192) == 7680);
static_assert(BackbufferSize(3840, 4, 8192) == 8192);
static_assert(BackbufferSize(5120, 4, 32768) == maxBackbuffer);

namespace {
UINT baseWidth, baseHeight, maxWidth, maxHeight;
bool pending, active;
int requestedScale;

void Resize(D3DPRESENT_PARAMETERS& pp, int scale) {
    pp.BackBufferWidth = scale == 1 ? baseWidth : BackbufferSize(baseWidth, scale, maxWidth);
    pp.BackBufferHeight = scale == 1 ? baseHeight : BackbufferSize(baseHeight, scale, maxHeight);
}

// Let MTX release its resources in the main loop, never inside a menu callback.
HRESULT WINAPI CheckDevice(IDirect3DDevice9* device) {
    const HRESULT status = device->TestCooperativeLevel();
    return pending && status == D3D_OK ? D3DERR_DEVICENOTRESET : status;
}

HRESULT WINAPI ResetDevice(IDirect3DDevice9* device) {
    auto& pp = At<D3DPRESENT_PARAMETERS>(0x765520);
    ReleaseSharpening();
    if (pending) Resize(pp, requestedScale);
    // BetterMTX's Reset hook releases its own targets and handles window mode transitions.
    const HRESULT result = device->Reset(&pp);
    if (FAILED(result) || !pending) return result;

    // MTX rebuilds render targets from pp but initializes Screen only at startup.
    auto& width = At<int>(0x765710);
    auto& height = At<int>(0x765714);
    const float sx = float(pp.BackBufferWidth) / width;
    const float sy = float(pp.BackBufferHeight) / height;
    At<float>(0x765724) *= sx;
    At<float>(0x765728) *= sy;
    At<int>(0x76572c) = int(At<int>(0x76572c) * sx);
    At<int>(0x765730) = int(At<int>(0x765730) * sy);
    width = pp.BackBufferWidth;
    height = pp.BackBufferHeight;
    active = pp.BackBufferWidth > baseWidth && pp.BackBufferHeight > baseHeight;
    pending = false;
    return result;
}

// MTX pushes D3DADAPTER_DEFAULT and D3DDEVTYPE_HAL at the first device attempt.
static HRESULT WINAPI CreateScaledDevice(IDirect3D9* d3d, HWND window, DWORD flags,
                                         D3DPRESENT_PARAMETERS* params, IDirect3DDevice9** device) {
    constexpr UINT adapter = D3DADAPTER_DEFAULT;
    constexpr auto type = D3DDEVTYPE_HAL;
    if (!GetModuleHandleA("BetterMTX.asi"))
        return d3d->CreateDevice(adapter, type, window, flags, params, device);
    baseWidth = params->BackBufferWidth;
    baseHeight = params->BackBufferHeight;
    maxWidth = maxHeight = maxBackbuffer;
    D3DCAPS9 caps;
    if (SUCCEEDED(d3d->GetDeviceCaps(adapter, type, &caps))) {
        maxWidth = caps.MaxTextureWidth;
        maxHeight = caps.MaxTextureHeight;
    }
    const int scale = SupersamplingScale();
    HRESULT result = E_FAIL;
    if (scale > 1) {
        // Exclusive mode requires a real display mode. Keep the existing output window.
        auto scaled = *params;
        scaled.Windowed = TRUE;
        scaled.SwapEffect = D3DSWAPEFFECT_DISCARD;
        Resize(scaled, scale);
        result = d3d->CreateDevice(adapter, type, window, flags, &scaled, device);
        if (SUCCEEDED(result)) *params = scaled;
    }
    if (FAILED(result)) result = d3d->CreateDevice(adapter, type, window, flags, params, device);
    if (SUCCEEDED(result)) {
        active = params->BackBufferWidth > baseWidth && params->BackBufferHeight > baseHeight;
        sharpening = SavedSharpening();
        InstallSharpening(*device, window);
    }
    return result;
}
}

bool SupersamplingActive() { return active; }

void RequestScale(int scale) {
    requestedScale = scale;
    pending = true;
    At<volatile BYTE>(0x765558) = 1;
}

bool InstallSupersampling() {
    // Replace push HWND/ HAL/ adapter/ d3d + call [ecx+40h] with push HWND/ d3d + call.
    if (std::memcmp(reinterpret_cast<void*>(0x5b8eae), "\x52\x56\x53\x50\xff\x51\x40", 7) ||
        std::memcmp(reinterpret_cast<void*>(0x4228b2), "\x8b\x08\x50\xff\x51\x0c", 6) ||
        std::memcmp(reinterpret_cast<void*>(0x4228df), "\x68\x20\x55\x76\x00\x50\xff\x52\x40", 9)) return false;
    const BYTE createDevice[] = {0x52, 0x50, 0xe8};
    WriteBytes(0x5b8eae, createDevice, sizeof(createDevice));
    RedirectCall(0x5b8eb0, CreateScaledDevice);
    // Intercept only MTX's device-lost loop; both wrappers dispatch through BetterMTX's vtable.
    const BYTE check[] = {0x50, 0xe8};
    WriteBytes(0x4228b2, check, sizeof(check));
    RedirectCall(0x4228b3, CheckDevice);
    const BYTE reset[] = {0x90, 0x90, 0x90, 0x50, 0xe8};
    WriteBytes(0x4228df, reset, sizeof(reset));
    RedirectCall(0x4228e3, ResetDevice);
    return true;
}
