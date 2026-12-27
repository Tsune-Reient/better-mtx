// See joycon2.h. One thread owns all the Bluetooth work; the SDL thread only reads and writes g_half / g_want.
#include "joycon2.h"

#include <windows.h>

#include <winrt/Windows.Devices.Bluetooth.Advertisement.h>
#include <winrt/Windows.Devices.Bluetooth.GenericAttributeProfile.h>
#include <winrt/Windows.Devices.Bluetooth.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Storage.Streams.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <mutex>
#include <vector>

#include "log.h"

namespace {

using namespace winrt;
using namespace Windows::Devices::Bluetooth;
using namespace Windows::Devices::Bluetooth::Advertisement;
using namespace Windows::Devices::Bluetooth::GenericAttributeProfile;
using namespace Windows::Storage::Streams;

constexpr uint16_t kNintendo = 0x0553;
constexpr guid kService{L"ab7de9be-89fe-49ad-828f-118f09df7fd0"}, kInput{L"ab7de9be-89fe-49ad-828f-118f09df7fd2"},
    kCommand{L"649d4ac9-8eb7-4e6c-af44-1ea54fe5f005"},
    kMotor[2] = {guid{L"289326cb-a471-485d-a8f4-240c14f18241"}, guid{L"fa19b0fb-cd1f-46a7-84a1-bbb09e00c149"}};
const char* const kName[2] = {"left", "right"};

struct Half {
    bool linked = false;
    ULONGLONG last = 0;               // last input report
    uint32_t buttons = 0;             // report 5: byte 0 right, 1 both, 2 left
    bool centred = false;
    float centre[2] = {2048, 2048}, range[2] = {1200, 1200}, stick[2] = {};   // -1..1, up and right positive
};
std::mutex g_mutex;   // everything here
Half g_half[2];
HdGrip g_want[2];
ULONGLONG g_wantAt = 0;
uint64_t g_found[2] = {};   // seen in sync mode, to connect

std::atomic<bool> g_run{false};
HANDLE g_thread = nullptr;
SDL_JoystickID g_id = 0;    // SDL thread

// ---- SDL's side ----

void SDLCALL Update(void*) {   // SDL asks for the state
    SDL_Joystick* j = SDL_GetJoystickFromID(g_id);
    if (!j) return;
    uint32_t b;
    float s[2][2];
    {
        std::lock_guard lock(g_mutex);
        b = (g_half[0].buttons & 0xFF2900) | (g_half[1].buttons & 0x0056FF);   // each half its own
        std::memcpy(s[0], g_half[0].stick, sizeof s[0]);
        std::memcpy(s[1], g_half[1].stick, sizeof s[1]);
    }
    static const struct { SDL_GamepadButton to; uint32_t bit; } kMap[] = {
        {SDL_GAMEPAD_BUTTON_WEST, 0x01}, {SDL_GAMEPAD_BUTTON_NORTH, 0x02}, {SDL_GAMEPAD_BUTTON_SOUTH, 0x04}, {SDL_GAMEPAD_BUTTON_EAST, 0x08},
        {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, 0x40}, {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, 0x400000},
        {SDL_GAMEPAD_BUTTON_BACK, 0x0100}, {SDL_GAMEPAD_BUTTON_START, 0x0200}, {SDL_GAMEPAD_BUTTON_RIGHT_STICK, 0x0400},
        {SDL_GAMEPAD_BUTTON_LEFT_STICK, 0x0800}, {SDL_GAMEPAD_BUTTON_GUIDE, 0x1000},
        {SDL_GAMEPAD_BUTTON_DPAD_DOWN, 0x010000}, {SDL_GAMEPAD_BUTTON_DPAD_UP, 0x020000},
        {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, 0x040000}, {SDL_GAMEPAD_BUTTON_DPAD_LEFT, 0x080000}};
    for (const auto& m : kMap) SDL_SetJoystickVirtualButton(j, m.to, (b & m.bit) != 0);
    auto axis = [&](SDL_GamepadAxis a, float v) { SDL_SetJoystickVirtualAxis(j, a, (Sint16)(std::clamp(v, -1.0f, 1.0f) * 32767)); };
    axis(SDL_GAMEPAD_AXIS_LEFTX, s[0][0]); axis(SDL_GAMEPAD_AXIS_LEFTY, -s[0][1]);
    axis(SDL_GAMEPAD_AXIS_RIGHTX, s[1][0]); axis(SDL_GAMEPAD_AXIS_RIGHTY, -s[1][1]);
    SDL_SetJoystickVirtualAxis(j, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, b & 0x800000 ? 32767 : -32768);   // ZL / ZR are switches
    SDL_SetJoystickVirtualAxis(j, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, b & 0x80 ? 32767 : -32768);
}

struct Sink : HdSink {
    bool Send(const HdGrip& left, const HdGrip& right) override {
        std::lock_guard lock(g_mutex);
        g_want[0] = left;
        g_want[1] = right;
        g_wantAt = GetTickCount64();
        return g_half[0].linked && g_half[1].linked;
    }
};

// ---- Bluetooth ----

struct Link {
    BluetoothLEDevice device{nullptr};
    GattDeviceService service{nullptr};
    GattCharacteristic input{nullptr}, command{nullptr}, motor{nullptr};
    event_token token{};
    uint8_t counter = 0;
    int stops = 0;             // "motors off" still to send (without an answer, so three times)

    void Write(const GattCharacteristic& c, const uint8_t* p, size_t n) {
        DataWriter w;
        w.WriteBytes(array_view<const uint8_t>(p, p + n));
        c.WriteValueAsync(w.DetachBuffer(), GattWriteOption::WriteWithoutResponse);
    }
    void Command(uint8_t id, uint8_t sub, std::initializer_list<uint8_t> data) {
        std::vector<uint8_t> p{id, 0x91, 0x01, sub, 0, (uint8_t)data.size(), 0, 0};
        p.insert(p.end(), data);
        Write(command, p.data(), p.size());
        Sleep(50);
    }
    void Motor(const HdGrip& g) {
        uint8_t p[42];
        JoyCon2Encode(g, counter++, p);
        Write(motor, p, sizeof p);
    }
    void Close() {
        try { if (input && token) input.ValueChanged(token); } catch (...) {}
        try { if (service) service.Close(); } catch (...) {}
        try { if (device) device.Close(); } catch (...) {}
        *this = Link{};
    }
    bool Open(int side, uint64_t address) {
        device = BluetoothLEDevice::FromBluetoothAddressAsync(address).get();
        if (!device) return false;
        for (int tries = 0; !service && tries < 5 && g_run; ++tries) {
            auto r = device.GetGattServicesForUuidAsync(kService, BluetoothCacheMode::Uncached).get();
            if (r.Status() == GattCommunicationStatus::Success && r.Services().Size()) service = r.Services().GetAt(0);
            else Sleep(300);
        }
        if (!service) return false;
        auto all = service.GetCharacteristicsAsync(BluetoothCacheMode::Uncached).get();
        if (all.Status() != GattCommunicationStatus::Success) return false;
        for (const auto& c : all.Characteristics()) {
            if (c.Uuid() == kInput) input = c;
            else if (c.Uuid() == kCommand) command = c;
            else if (c.Uuid() == kMotor[side]) motor = c;
        }
        if (!input || !command || !motor) return false;
        Command(0x0C, 0x02, {0x23, 0, 0, 0});   // buttons, sticks, rumble
        Command(0x0C, 0x04, {0x23, 0, 0, 0});
        Command(0x09, 0x07, {0x01, 0, 0, 0, 0, 0, 0, 0});   // player 1 light
        token = input.ValueChanged([side](const GattCharacteristic&, const GattValueChangedEventArgs& a) {
            const IBuffer b = a.CharacteristicValue();
            JoyCon2Report(side, b.data(), b.Length());
        });
        return input.WriteClientCharacteristicConfigurationDescriptorAsync(GattClientCharacteristicConfigurationDescriptorValue::Notify).get() ==
               GattCommunicationStatus::Success;
    }
};

void Work() {
    init_apartment();
    Link link[2];
    BluetoothLEAdvertisementWatcher watch{nullptr};
    ULONGLONG watchAt = 0, motorAt = 0;
    bool warned = false;
    auto stopWatch = [&] {
        if (watch) try { watch.Stop(); } catch (...) {}
        watch = nullptr;
    };
    Log("Joy-Con 2: looking for them (hold the sync button on both)");
    while (g_run) {
        const ULONGLONG now = GetTickCount64();
        bool on[2];
        uint64_t found[2];
        ULONGLONG last[2], wantAt;
        {
            std::lock_guard lock(g_mutex);
            for (int s = 0; s < 2; ++s) { on[s] = g_half[s].linked; last[s] = g_half[s].last; found[s] = g_found[s]; g_found[s] = 0; }
            wantAt = g_wantAt;
        }
        for (int s = 0; s < 2; ++s) {
            if (on[s] && now > last[s] + 3000) {   // out of reach, switched off (or asleep)
                Log("Joy-Con 2: %s one gone", kName[s]);
                JoyCon2Link(s, false);
                link[s].Close();
                on[s] = false;
            }
            if (on[s] || !found[s]) continue;
            stopWatch();   // connecting while scanning is unreliable
            bool ok = false;
            try { ok = link[s].Open(s, found[s]); } catch (const hresult_error& e) { Log("Joy-Con 2: %s one: error %08lX", kName[s], (unsigned long)e.code()); }
            Log("Joy-Con 2: %s one %s", kName[s], ok ? "connected" : "found, but it didn't connect");
            if (ok) { JoyCon2Link(s, true); on[s] = true; }
            else link[s].Close();
        }
        const bool both = on[0] && on[1];
        if (both) stopWatch();
        else {
            if (watch && watch.Status() == BluetoothLEAdvertisementWatcherStatus::Aborted) {
                watch = nullptr;
                if (!warned) Log("Joy-Con 2: the search was stopped, is Bluetooth on? Trying again every 5 s");
                warned = true;
            }
            if (!watch && now - watchAt > 5000) {
                watchAt = now;
                try {
                    watch = BluetoothLEAdvertisementWatcher();
                    watch.ScanningMode(BluetoothLEScanningMode::Passive);
                    watch.Received([](const auto&, const BluetoothLEAdvertisementReceivedEventArgs& a) {
                        for (const auto& m : a.Advertisement().ManufacturerData()) {
                            if (m.CompanyId() != kNintendo) continue;
                            const IBuffer b = m.Data();
                            const int s = JoyCon2Side(b.data(), b.Length());
                            std::lock_guard lock(g_mutex);
                            if (s >= 0 && !g_half[s].linked) g_found[s] = a.BluetoothAddress();
                        }
                    });
                    watch.Start();
                } catch (const hresult_error& e) {
                    watch = nullptr;
                    if (!warned) Log("Joy-Con 2: can't search, is Bluetooth on? (%08lX)", (unsigned long)e.code());
                    warned = true;
                }
            }
        }
        if (now - motorAt >= 24) {   // SDL's pace for a pair
            motorAt = now;
            HdGrip g[2];
            const bool want = JoyCon2Wanted(g) && both && now < wantAt + 500;   // the SDL thread keeps asking while it rumbles
            for (int s = 0; s < 2; ++s) {
                if (!on[s]) continue;
                if (want) link[s].stops = 3;
                else if (link[s].stops) { --link[s].stops; g[s] = {}; }
                else continue;
                try { link[s].Motor(g[s]); } catch (...) {}
            }
        }
        Sleep(both ? 6 : 50);
    }
    stopWatch();
    for (int s = 0; s < 2; ++s) {
        if (link[s].stops) try { link[s].Motor({}); Sleep(30); } catch (...) {}
        JoyCon2Link(s, false);
        link[s].Close();
    }
}

DWORD WINAPI Thread(LPVOID) {
    try { Work(); }   // (without WinRT, before Windows 8, Start doesn't get here)
    catch (const hresult_error& e) { Log("Joy-Con 2: stopped, error %08lX", (unsigned long)e.code()); }
    catch (...) { Log("Joy-Con 2: stopped"); }
    for (int s = 0; s < 2; ++s) JoyCon2Link(s, false);
    return 0;
}

}  // namespace

void JoyCon2Start() {
    // C++/WinRT loads combase.dll on first use, so the plugin itself still loads on a Windows without it (this export: 8 and up).
    if (!GetProcAddress(GetModuleHandleA("kernel32.dll"), "GetSystemTimePreciseAsFileTime")) { Log("Joy-Con 2: needs Windows 10"); return; }
    if (g_run.exchange(true)) return;
    g_thread = CreateThread(nullptr, 0, Thread, nullptr, 0, nullptr);
}

void JoyCon2Stop() {
    if (!g_run.exchange(false) || !g_thread) return;
    WaitForSingleObject(g_thread, 1500);
    CloseHandle(g_thread);
    g_thread = nullptr;
}

void JoyCon2Tick() {
    bool both;
    {
        std::lock_guard lock(g_mutex);
        both = g_half[0].linked && g_half[1].linked;
    }
    if (!both) { JoyCon2Detach(); return; }
    if (g_id) return;
    SDL_VirtualJoystickDesc d;
    SDL_INIT_INTERFACE(&d);
    d.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    d.naxes = SDL_GAMEPAD_AXIS_COUNT;
    d.nbuttons = SDL_GAMEPAD_BUTTON_DPAD_RIGHT + 1;
    d.name = "Joy-Con 2 (L/R)";
    d.Update = Update;
    g_id = SDL_AttachVirtualJoystick(&d);
    if (!g_id) {
        static bool logged = false;
        if (!logged) Log("Joy-Con 2: no controller: %s", SDL_GetError());
        logged = true;
    }
}

void JoyCon2Detach() {
    if (g_id) SDL_DetachVirtualJoystick(g_id);
    g_id = 0;
}

bool JoyCon2IsOurs(SDL_JoystickID id) { return id && id == g_id; }
std::shared_ptr<HdSink> JoyCon2Rumble() { return std::make_shared<Sink>(); }

int JoyCon2Side(const uint8_t* d, size_t n) {
    if (n < 16 || d[0] != 1 || d[1] != 0 || d[2] != 3 || d[3] != 0x7E || d[4] != 0x05 || d[6] != 0x20) return -1;
    for (int i = 10; i < 16; ++i) if (d[i]) return -1;   // calling its own console: leave it alone
    return d[5] == 0x67 ? 0 : d[5] == 0x66 ? 1 : -1;
}

void JoyCon2Link(int side, bool on) {
    std::lock_guard lock(g_mutex);
    g_half[side] = Half{};
    g_half[side].linked = on;
    g_half[side].last = GetTickCount64();
}

void JoyCon2Report(int side, const uint8_t* r, size_t n) {
    if (n < 0x10) return;
    const uint8_t* p = r + (side ? 0x0D : 0x0A);
    const int raw[2] = {p[0] | (p[1] & 0x0F) << 8, p[1] >> 4 | p[2] << 4};
    std::lock_guard lock(g_mutex);
    Half& h = g_half[side];
    h.last = GetTickCount64();
    h.buttons = r[4] | r[5] << 8 | r[6] << 16;
    if (!raw[0] && !raw[1]) return;   // sticks not on yet
    if (!h.centred) {   // uncalibrated: where it rests when it connects, unless it's being held
        h.centred = true;
        for (int i = 0; i < 2; ++i) if (std::abs(raw[i] - 2048) < 400) h.centre[i] = (float)raw[i];
    }
    for (int i = 0; i < 2; ++i) {
        const float d = raw[i] - h.centre[i];
        h.range[i] = std::max(h.range[i], std::fabs(d));   // learns how far it goes
        h.stick[i] = d / h.range[i];
    }
}

// As SDL and joycon2cpp do it: one sample of { high tone, strength, low tone, strength }, 10 bits each. How the tones are coded
// isn't documented: SDL's two are kept, only the strength changes. 29000 is SDL's limit, more could harm the motors.
void JoyCon2Encode(const HdGrip& g, uint8_t counter, uint8_t out[42]) {
    std::memset(out, 0, 42);
    auto strength = [](float a) { return (int)(std::clamp(a, 0.0f, 1.0f) * 29000); };
    const int ha = strength(g.hi.amp), la = strength(g.lo.amp), hf = 0x187, lf = 0x112;
    out[1] = 0x50 | (counter & 0x0F);
    out[2] = hf & 0xFF;
    out[3] = (uint8_t)((ha >> 4 & 0xFC) | (hf >> 8 & 3));
    out[4] = (uint8_t)(ha >> 12 | lf << 4);
    out[5] = (uint8_t)((la & 0xC0) | (lf >> 4 & 0x3F));
    out[6] = (uint8_t)(la >> 8);
}

bool JoyCon2Wanted(HdGrip out[2]) {
    std::lock_guard lock(g_mutex);
    out[0] = g_want[0];
    out[1] = g_want[1];
    return out[0].lo.amp > 0 || out[0].hi.amp > 0 || out[1].lo.amp > 0 || out[1].hi.amp > 0;
}
