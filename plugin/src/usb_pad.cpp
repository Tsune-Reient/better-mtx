// Sony controllers on the cable (see usb_pad.h).
//  * Which sound device is the controller's: the endpoint's connector leads to the USB device, whose path has vendor and product.
//  * The DualSense plays USB sound on its headset jack until told otherwise, headset or not (hid-playstation in Linux, 2025: "the default
//    audio output path ... is set to headphones"). Output report 0x02 (USB, the block starts at byte 1): [1] 0x20 speaker volume + 0x80 audio
//    control allowed, [2] 0x80 audio control 2 allowed, [6] speaker volume (0x3D..0x64), [8] bits 4-5 the path (3: the right channel to the
//    speaker), [38] bits 0-2 preamp. Only what these flags allow is taken, so SDL's lightbar and triggers stay as they are.
//  * DualShock 4: report 0x05, the block of its Bluetooth report (ds4_speaker.cpp) two bytes earlier: [1] 0xF0 volumes allowed,
//    [19] [20] headphones, [21] microphone, [22] speaker.
//  * Input report 0x01: headset in: DualSense [54] bit 0, DualShock 4 [30] bit 5.
#include "usb_pad.h"

#include <audioclient.h>
#include <devicetopology.h>
#include <endpointvolume.h>
#include <hidsdi.h>
#include <mmdeviceapi.h>
#include <setupapi.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>

#include "log.h"

namespace {
const wchar_t* const kIds4[] = {L"pid_05c4", L"pid_09cc", L"pid_0ba0"};   // the last: Sony's wireless adaptor for the DualShock 4
const wchar_t* const kIds5[] = {L"pid_0ce6", L"pid_0df2"};                // the last: DualSense Edge
bool Ours(SonyPad kind, std::wstring p) {
    std::transform(p.begin(), p.end(), p.begin(), [](wchar_t c) { return (wchar_t)towlower(c); });
    if (p.find(L"vid_054c") == std::wstring::npos) return false;
    if (kind == SonyPad::DualShock4) { for (const wchar_t* id : kIds4) if (p.find(id) != std::wstring::npos) return true; }
    else for (const wchar_t* id : kIds5) if (p.find(id) != std::wstring::npos) return true;
    return false;
}
template <class T> void Drop(T*& p) { if (p) { p->Release(); p = nullptr; } }

// The path of the hardware behind an endpoint
std::wstring HardwareOf(IMMDevice* dev) {
    IDeviceTopology* top = nullptr;
    IConnector* con = nullptr;
    LPWSTR id = nullptr;
    std::wstring s;
    if (SUCCEEDED(dev->Activate(__uuidof(IDeviceTopology), CLSCTX_ALL, nullptr, (void**)&top)) && SUCCEEDED(top->GetConnector(0, &con)) &&
        SUCCEEDED(con->GetDeviceIdConnectedTo(&id)) && id) {
        s = id;
        CoTaskMemFree(id);
    }
    Drop(con);
    Drop(top);
    return s;
}
std::wstring IdOf(IMMDevice* dev) {
    LPWSTR id = nullptr;
    std::wstring s;
    if (dev && SUCCEEDED(dev->GetId(&id)) && id) { s = id; CoTaskMemFree(id); }
    return s;
}
std::atomic<int> g_owner{0};
}  // namespace

void SpeakerOwner(SonyPad kind) { g_owner = (int)kind; }
bool SpeakerMine(SonyPad kind) { const int o = g_owner; return !o || o == (int)kind; }

bool UsbPad::Open(SonyPad kind) {
    Close();
    kind_ = kind;
    const char* name = kind == SonyPad::DualShock4 ? "DualShock 4" : "DualSense";
    thread_local const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(com) && com != RPC_E_CHANGED_MODE) return false;
    IMMDeviceEnumerator* en = nullptr;
    IMMDeviceCollection* all = nullptr;
    IMMDevice* dev = nullptr;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void**)&en))) return false;
    UINT n = 0;
    if (SUCCEEDED(en->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &all)) && all) all->GetCount(&n);
    for (UINT i = 0; i < n && !dev; ++i) {
        IMMDevice* d = nullptr;
        if (FAILED(all->Item(i, &d)) || !d) continue;
        if (Ours(kind, HardwareOf(d))) dev = d; else d->Release();
    }
    Drop(all);
    default_ = false;
    if (dev) {
        IMMDevice* def = nullptr;
        if (SUCCEEDED(en->GetDefaultAudioEndpoint(eRender, eConsole, &def)) && def) default_ = IdOf(def) == IdOf(dev);
        Drop(def);
    }
    Drop(en);
    if (!dev) return false;
    WAVEFORMATEX* wf = nullptr;
    HRESULT hr = dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void**)&client_);
    if (SUCCEEDED(hr)) hr = client_->GetMixFormat(&wf);
    const bool isFloat = SUCCEEDED(hr) && wf->wBitsPerSample == 32;   // Windows' mixer always is
    if (SUCCEEDED(hr) && !isFloat) hr = E_FAIL;
    if (SUCCEEDED(hr)) {
        rate_ = (int)wf->nSamplesPerSec;
        channels_ = wf->nChannels;
        hr = client_->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_NOPERSIST, 60 * 10000, 0, wf, nullptr);
    }
    if (SUCCEEDED(hr)) hr = client_->GetBufferSize(&buffer_);
    if (SUCCEEDED(hr)) hr = client_->GetService(__uuidof(IAudioRenderClient), (void**)&render_);
    if (SUCCEEDED(hr)) hr = client_->Start();
    if (wf) CoTaskMemFree(wf);
    float vol = -1;
    gain_ = 1;
    BOOL mute = FALSE;
    IAudioEndpointVolume* ev = nullptr;
    if (SUCCEEDED(dev->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, (void**)&ev)) && ev) {
        float dB = 0;
        ev->GetMasterVolumeLevelScalar(&vol);
        ev->GetMute(&mute);
        gain_ = SUCCEEDED(ev->GetMasterVolumeLevel(&dB)) ? std::clamp(std::pow(10.0f, -dB / 20.0f), 1.0f, 4.0f) : 1.0f;
    }
    Drop(ev);
    dev->Release();
    static HRESULT told[3] = {1, 1, 1};
    if (FAILED(hr)) {
        if (told[(int)kind] != hr) Log("%s on the cable: its sound device can't be used (%08lX)", name, hr);
        told[(int)kind] = hr;
        Close();
        return false;
    }
    told[(int)kind] = 1;
    HidOpen();
    gainSent_ = -1;
    nextTick_ = 0;
    speaker_ = !default_;
    Log("%s on the cable: sound device with %d channels, %d Hz, Windows' volume for it %.0f %% (made up for: x%.2f)%s%s", name, channels_, rate_, vol * 100, gain_, mute ? " (muted)" : "",
        default_ ? ", the default device: Windows plays the game there already" : "");
    return true;
}

void UsbPad::Close() {
    if (path_ && hid_) SpeakerPath(false, 0);
    path_ = false;
    if (client_) client_->Stop();
    Drop(render_);
    Drop(client_);
    if (hid_) { CancelIoEx(hid_, nullptr); CloseHandle(hid_); hid_ = nullptr; }
    if (ev_) { CloseHandle(ev_); ev_ = nullptr; }
}

int UsbPad::Room(int queuedMs) {
    UINT32 waiting = 0;
    if (!client_) return -1;
    if (const HRESULT hr = client_->GetCurrentPadding(&waiting); FAILED(hr)) {
        Log("controller on the cable: sound device gone (%08lX)", hr);
        path_ = false;   // nothing to tell it any more
        Close();
        return -1;
    }
    return std::max(0, std::min(rate_ * queuedMs / 1000, (int)buffer_) - (int)waiting);
}

bool UsbPad::Write(const float* frames, int n) {
    BYTE* p = nullptr;
    if (!render_ || n <= 0 || FAILED(render_->GetBuffer((UINT32)n, &p)) || !p) return false;
    std::memcpy(p, frames, (size_t)n * channels_ * sizeof(float));
    return SUCCEEDED(render_->ReleaseBuffer((UINT32)n, 0));
}

bool UsbPad::HidOpen() {
    GUID guid;
    HidD_GetHidGuid(&guid);
    HDEVINFO set = SetupDiGetClassDevsW(&guid, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (set == INVALID_HANDLE_VALUE) return false;
    SP_DEVICE_INTERFACE_DATA ifd{sizeof ifd};
    for (DWORD i = 0; !hid_ && SetupDiEnumDeviceInterfaces(set, nullptr, &guid, i, &ifd); ++i) {
        alignas(8) BYTE raw[1024];
        auto* det = (SP_DEVICE_INTERFACE_DETAIL_DATA_W*)raw;
        det->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        if (!SetupDiGetDeviceInterfaceDetailW(set, &ifd, det, sizeof raw, nullptr, nullptr) || !Ours(kind_, det->DevicePath)) continue;
        HANDLE h = CreateFileW(det->DevicePath, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
        if (h == INVALID_HANDLE_VALUE) continue;
        PHIDP_PREPARSED_DATA pp = nullptr;
        HIDP_CAPS caps{};
        if (HidD_GetPreparsedData(h, &pp)) { HidP_GetCaps(pp, &caps); HidD_FreePreparsedData(pp); }
        if (caps.OutputReportByteLength < 32 || caps.InputReportByteLength < 55) { CloseHandle(h); continue; }
        hid_ = h;
        outLen_ = caps.OutputReportByteLength;
        inLen_ = caps.InputReportByteLength;
        ev_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    }
    SetupDiDestroyDeviceInfoList(set);
    if (!hid_) Log("controller on the cable: its settings can't be reached, the speaker may stay silent");
    return hid_ != nullptr;
}

int UsbPad::HeadsetIn() {
    if (!hid_) return -1;
    buf_.assign(inLen_, 0);
    HidD_FlushQueue(hid_);   // the newest report, not one from seconds ago
    OVERLAPPED ov{};
    ov.hEvent = ev_;
    ResetEvent(ev_);
    DWORD got = 0;
    BOOL ok = ReadFile(hid_, buf_.data(), inLen_, &got, &ov);
    if (!ok && GetLastError() == ERROR_IO_PENDING) {
        if (WaitForSingleObject(ev_, 10) != WAIT_OBJECT_0) CancelIoEx(hid_, &ov);
        ok = GetOverlappedResult(hid_, &ov, &got, TRUE);
    }
    if (!ok || got < 55 || buf_[0] != 0x01) return -1;
    return kind_ == SonyPad::DualSense ? buf_[54] & 1 : (buf_[30] >> 5) & 1;
}

void UsbPad::SpeakerPath(bool on, int preGain) {
    if (!hid_) return;
    buf_.assign(outLen_, 0);
    if (kind_ == SonyPad::DualSense) {
        if (outLen_ < 48) return;
        buf_[0] = 0x02;
        buf_[1] = 0x80 | 0x20;
        buf_[2] = 0x80;
        buf_[6] = 0x64;
        buf_[8] = on ? 0x30 : 0x00;
        buf_[38] = (unsigned char)std::clamp(preGain, 0, 7);
    } else {
        if (!on) return;   // nothing switched on: only the volumes
        buf_[0] = 0x05;
        buf_[1] = 0xF0;
        buf_[2] = 0x04;
        buf_[19] = buf_[20] = 0x38;
        buf_[22] = 0x40;
        buf_[23] = 0x85;
    }
    OVERLAPPED ov{};
    ov.hEvent = ev_;
    ResetEvent(ev_);
    DWORD n = 0;
    BOOL ok = WriteFile(hid_, buf_.data(), outLen_, &n, &ov);
    if (!ok && GetLastError() == ERROR_IO_PENDING) {
        if (WaitForSingleObject(ev_, 30) != WAIT_OBJECT_0) CancelIoEx(hid_, &ov);
        ok = GetOverlappedResult(hid_, &ov, &n, TRUE);
    }
    static int told = 0;
    if (!ok && told++ < 3) Log("controller on the cable: speaker setting not taken (%lu)", GetLastError());
}

void UsbPad::Tick(int preGain, bool wantSpeaker) {
    const DWORD now = GetTickCount();
    if (!client_ || (nextTick_ && (int)(now - nextTick_) < 0)) return;
    const bool first = !nextTick_;
    nextTick_ = now + 2000;
    if (!nextTick_) nextTick_ = 1;
    const int in = HeadsetIn();
    const bool free = !default_ && in != 1;
    if (first || free != speaker_) Log("controller on the cable: %s", default_ ? "its speaker is left to Windows" : in == 1 ? "a headset is plugged in, no sounds from its speaker" : in == 0 ? "speaker free" : "headset or not isn't known, speaker used");
    speaker_ = free;
    const bool on = free && wantSpeaker;
    if (on != path_ || (on && (preGain != gainSent_ || first))) {
        SpeakerPath(on, preGain);
        path_ = on;
        gainSent_ = preGain;
    }
}
