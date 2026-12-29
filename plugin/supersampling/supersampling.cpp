#include "engine.h"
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

static ScaledDeviceCallback scaledDevice;

// MTX pushes D3DADAPTER_DEFAULT and D3DDEVTYPE_HAL at the first device attempt.
static HRESULT WINAPI CreateScaledDevice(IDirect3D9* d3d, HWND window, DWORD flags,
                                         D3DPRESENT_PARAMETERS* params, IDirect3DDevice9** device) {
    constexpr UINT adapter = D3DADAPTER_DEFAULT;
    constexpr auto type = D3DDEVTYPE_HAL;
    const int scale = SupersamplingScale();
    if (scale > 1) {
        D3DCAPS9 caps;
        UINT maxWidth = maxBackbuffer, maxHeight = maxBackbuffer;
        if (SUCCEEDED(d3d->GetDeviceCaps(adapter, type, &caps))) {
            maxWidth = caps.MaxTextureWidth;
            maxHeight = caps.MaxTextureHeight;
        }
        // Exclusive mode requires a real display mode. Keep the existing output window.
        auto scaled = *params;
        scaled.Windowed = TRUE;
        scaled.SwapEffect = D3DSWAPEFFECT_DISCARD;
        scaled.BackBufferWidth = BackbufferSize(params->BackBufferWidth, scale, maxWidth);
        scaled.BackBufferHeight = BackbufferSize(params->BackBufferHeight, scale, maxHeight);
        // Dispatch through the vtable so BetterMTX still handles presentation and resets.
        const HRESULT result = d3d->CreateDevice(adapter, type, window, flags, &scaled, device);
        if (SUCCEEDED(result)) {
            if (scaledDevice && scaled.BackBufferWidth > params->BackBufferWidth &&
                scaled.BackBufferHeight > params->BackBufferHeight)
                scaledDevice(*device, window);
            *params = scaled;
            return result;
        }
    }
    return d3d->CreateDevice(adapter, type, window, flags, params, device);
}

void InstallSupersampling(ScaledDeviceCallback onScaled) {
    // Replace push HWND/ HAL/ adapter/ d3d + call [ecx+40h] with push HWND/ d3d + call.
    if (std::memcmp(reinterpret_cast<void*>(0x5b8eae), "\x52\x56\x53\x50\xff\x51\x40", 7)) return;
    scaledDevice = onScaled;
    const BYTE createDevice[] = {0x52, 0x50, 0xe8};
    WriteBytes(0x5b8eae, createDevice, sizeof(createDevice));
    RedirectCall(0x5b8eb0, CreateScaledDevice);
}
