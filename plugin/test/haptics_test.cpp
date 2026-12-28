// Drives haptics.cpp on SDL's virtual controllers (no hardware, no game) and checks what a Switch Pro Controller that takes
// HD Rumble packets, one that refuses them (joined Joy-Cons, Switch 2) and a plain pad are sent while riding, and that they stop.
#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

#include "../src/config.h"
#include "../src/ds5_haptics.h"
#include "../src/haptics.h"

// what haptics.cpp needs from the rest of the plugin
Config g_cfg;
static bool g_frontEnd = false;
bool GameInFrontEnd() { return g_frontEnd; }
bool GameMenuOpen() { return false; }
bool GameInPaddock() { return false; }
void SpeakerSetLightbar(unsigned) {}
void Ds5HapticsFeed(const Ds5HapticFeed&) {}
bool Ds5HapticsLive() { return false; }

static int g_bad = 0;
static void Check(bool ok, const char* what) { std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what); if (!ok) ++g_bad; }

struct Hd { Uint64 at; Uint8 b[8]; };
struct Plain { Uint64 at; Uint16 low, high; };
struct Pad {
    bool takesHd = false;
    std::vector<Hd> hd;
    std::vector<Plain> plain;
    SDL_Gamepad* g = nullptr;
    HapticOutput out;
    static bool SDLCALL Effect(void* u, const void* data, int size) {
        auto* p = (Pad*)u;
        if (!p->takesHd || size != 10 || *(const Uint8*)data != 0x10) return SDL_Unsupported();
        Hd h{SDL_GetTicks()};
        std::memcpy(h.b, (const Uint8*)data + 2, 8);
        p->hd.push_back(h);
        return true;
    }
    static bool SDLCALL Rumble(void* u, Uint16 low, Uint16 high) { ((Pad*)u)->plain.push_back({SDL_GetTicks(), low, high}); return true; }
    bool Open(bool hdOk) {
        takesHd = hdOk;
        SDL_VirtualJoystickDesc d;
        SDL_INIT_INTERFACE(&d);
        d.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        d.naxes = SDL_GAMEPAD_AXIS_COUNT;
        d.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        d.name = "test pad";
        d.userdata = this;
        d.Rumble = Rumble;
        d.SendEffect = Effect;
        const SDL_JoystickID id = SDL_AttachVirtualJoystick(&d);
        g = id ? SDL_OpenGamepad(id) : nullptr;
        if (!g) std::printf("      no virtual controller: %s\n", SDL_GetError());
        return g != nullptr;
    }
    void Run(PadKind k, HapticInputs in, int ms) {   // as the controller thread: every 4 ms; a landing is one tick
        hd.clear(); plain.clear();
        for (const Uint64 end = SDL_GetTicks() + ms; SDL_GetTicks() < end; in.landing = 0) {
            HapticsUpdate(g, k, in, out);
            SDL_UpdateGamepads();
            SDL_Delay(4);
        }
    }
    int Amp(int grip, bool high) const {   // strongest seen, 0..100
        int m = 0;
        for (const Hd& h : hd) {
            const Uint8* b = h.b + grip * 4;
            m = std::max(m, high ? b[1] >> 1 : (b[3] - 0x40) * 2 + (b[2] >> 7));
        }
        return m;
    }
    int LowTone(int grip) const { return hd.empty() ? 0 : hd.back().b[grip * 4 + 2] & 0x7F; }
    bool Silent() const { static const Uint8 n[8] = {0, 1, 0x40, 0x40, 0, 1, 0x40, 0x40}; return !hd.empty() && !std::memcmp(hd.back().b, n, 8); }
    float Avg(bool small) const { double s = 0; for (const Plain& p : plain) s += small ? p.high : p.low; return plain.empty() ? 0 : (float)(s / plain.size() / 655.35); }
    int Max(bool small) const { int m = 0; for (const Plain& p : plain) m = std::max<int>(m, small ? p.high : p.low); return m * 100 / 65535; }
    bool PlainOn() const { return std::any_of(plain.begin(), plain.end(), [](const Plain& p) { return p.low || p.high; }); }
    bool PlainOff() const { return !plain.empty() && !plain.back().low && !plain.back().high; }
};

int main() {
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (!SDL_Init(SDL_INIT_GAMEPAD)) { std::printf("SDL_Init: %s\n", SDL_GetError()); return 1; }
    g_cfg.engineIdle = 0;
    HapticInputs idle, still, gas, gasHigh, brake, land, crash;
    still.onBike = still.terrainValid = true; still.speed = 15;
    gas = brake = land = crash = still;
    gas.throttle = 1; gas.revs = 0.2f; gasHigh = gas; gasHigh.revs = 1;
    brake.brake = 1;
    land.landing = 8; land.throttle = 0.06f;
    crash.rumbleBig = crash.rumbleSmall = 1;
    {
        Pad p;
        if (!p.Open(true)) return 1;
        g_frontEnd = true;
        p.Run(PadKind::Switch, crash, 200);
        Check(p.hd.size() == 1 && p.Silent() && !p.PlainOn(), "HD: main menu: one silent packet to find out, nothing more");
        g_frontEnd = false;
        p.Run(PadKind::Switch, gas, 400);
        Check(p.Amp(1, false) > 10 && !p.Amp(0, false) && !p.Amp(0, true), "HD: gas: engine in the right grip only");
        const int tone = p.LowTone(1);
        Uint64 closest = 1000;
        for (size_t i = 1; i < p.hd.size(); ++i) closest = std::min(closest, p.hd[i].at - p.hd[i - 1].at);
        std::printf("      %zu packets in 400 ms, closest %llu ms apart, strength %d\n", p.hd.size(), closest, p.Amp(1, false));
        Check(p.hd.size() > 6 && closest >= 29, "HD: about 30 packets a second, not more");
        p.Run(PadKind::Switch, gasHigh, 300);
        Check(p.LowTone(1) > tone, "HD: the tone rises with the revs");
        p.Run(PadKind::Switch, brake, 300);
        Check(p.Amp(0, false) > 10 && !p.Amp(1, false), "HD: brake: left grip only");
        p.Run(PadKind::Switch, land, 300);
        Check(p.Amp(0, false) > 30 && p.Amp(1, false) > 30, "HD: landing: both grips");
        p.Run(PadKind::Switch, crash, 300);
        Check(p.Amp(0, false) > 50 && p.Amp(1, false) > 50 && p.Amp(0, true) > 50, "HD: the game's own rumble: both grips");
        p.Run(PadKind::Switch, idle, 300);
        Check(p.hd.size() == 1 && p.Silent(), "HD: paused: silent once, then nothing");
        p.Run(PadKind::Switch, gas, 200);
        p.hd.clear();
        HapticsReset(p.g, PadKind::Switch, p.out);
        Check(p.Silent() && !p.out.switchOn, "HD: controller put aside: silent");
        p.Run(PadKind::Switch, gas, 200);
        g_cfg.switchHdRumble = false;
        p.Run(PadKind::Switch, gas, 200);
        Check(p.Silent() && p.hd.size() == 1 && p.PlainOn(), "HD switched off while riding: silent, plain rumble takes over");
        g_cfg.switchHdRumble = true;
        SDL_CloseGamepad(p.g);
    }
    {
        struct Own : HdSink {   // Joy-Cons: not through SDL
            int sent = 0, refuse = 0;
            HdGrip l, r;
            bool Send(const HdGrip& a, const HdGrip& b) override { if (refuse > 0) { --refuse; return false; } ++sent; l = a; r = b; return true; }
        };
        Pad p;
        if (!p.Open(false)) return 1;
        auto own = std::make_shared<Own>();
        own->refuse = 1;   // busy at first
        p.out.hd = own;
        p.Run(PadKind::Switch, gas, 300);
        Check(own->sent > 5 && own->r.lo.amp > 0 && !own->l.lo.amp && p.hd.empty() && !p.PlainOn(), "Joy-Cons: HD Rumble their own way, engine on the right");
        own->refuse = 3;
        p.Run(PadKind::Switch, idle, 300);
        Check(!own->l.lo.amp && !own->r.lo.amp && !p.out.switchOn, "Joy-Cons: the stop is repeated until it goes out");
        SDL_CloseGamepad(p.g);
    }
    for (PadKind k : {PadKind::Switch, PadKind::Other}) {
        Pad p;
        if (!p.Open(false)) return 1;
        p.Run(k, gas, 300);
        const bool on = p.PlainOn();
        p.Run(k, idle, 300);
        Check(on && p.PlainOff() && p.hd.empty(), k == PadKind::Switch ? "Switch kind without HD packets: plain rumble, and it stops"
                                                                       : "plain pad: plain rumble, and it stops");
        SDL_CloseGamepad(p.g);
    }
    for (PadKind k : {PadKind::Xbox, PadKind::Other}) {   // two motors: an Xbox 360 pad, a generic one
        g_cfg.engineIdle = 0.2f;
        Pad p;
        if (!p.Open(false)) return 1;
        std::printf("%s\n", k == PadKind::Xbox ? "Xbox 360" : "generic");
        auto run = [&](const char* what, const HapticInputs& in) {
            p.Run(k, in, 250);   // settle, then measure
            p.Run(k, in, 700);
            std::printf("      %-22s big %4.1f%% (max %d)  small %4.1f%% (max %d)  %zu sent\n", what, p.Avg(false), p.Max(false), p.Avg(true), p.Max(true), p.plain.size());
            return std::pair<float, float>(p.Avg(false), p.Avg(true));
        };
        HapticInputs stand = still, half = gas, stop = brake, coast = still;
        stand.speed = 0; half.throttle = 0.35f; stop.speed = 0;
        p.Run(k, stand, 300);
        Check(p.plain.empty() && !p.out.low && !p.out.high, "two motors: nothing at idle, IdleBuzz or not");
        const auto lo = run("full gas, low revs", gas), hi = run("full gas, high revs", gasHigh);
        const auto part = run("a third gas, low revs", half);
        HapticInputs partHigh = half; partHigh.revs = 1;
        const auto ph = run("a third gas, high revs", partHigh);
        Check(lo.first > 0 && lo.second > 0 && hi.first > 0 && hi.second > 0, "two motors: both work on the gas");
        Check(lo.first > 1.1f * lo.second && hi.second > 1.5f * hi.first, "two motors: big one leads at low revs, small one at high");
        Check(hi.second > 1.5f * lo.second, "two motors: the buzz grows clearly with the revs");
        Check(lo.first > 1.2f * part.first && hi.second > 1.4f * ph.second, "two motors: more gas, more of both");
        p.Run(k, still, 300);
        Check(p.PlainOff() && !p.out.low && !p.out.high, "two motors: silent once the gas is let go");
        p.Run(k, stop, 300);
        Check(p.plain.empty() && !p.out.low && !p.out.high, "two motors: brake held while standing: nothing");
        run("brake, 54 km/h", brake);
        Check(p.PlainOn(), "two motors: braking is felt");
        HapticInputs rev = gas;
        p.Run(k, rev, 400); const float steady = p.Avg(false);
        rev.revs = 0.7f; p.Run(k, rev, 250);
        std::printf("      revs jump: big %.1f%% -> %.1f%%\n", steady, p.Avg(false));
        Check(p.Avg(false) > steady, "two motors: the big one surges while the engine pulls");
        p.Run(k, crash, 200);
        Check(p.Max(false) > 80 && p.Max(true) > 80, "two motors: the game's own rumble at full strength");
        p.Run(k, idle, 200);
        Check(p.PlainOff(), "two motors: paused: silent");
        Uint64 closest = 1000;
        p.Run(k, gasHigh, 600);
        for (size_t i = 1; i < p.plain.size(); ++i) closest = std::min(closest, p.plain[i].at - p.plain[i - 1].at);
        Check(closest >= 19, "two motors: at most 50 changes a second");
        HapticsReset(p.g, k, p.out);
        Check(!p.plain.back().low && !p.plain.back().high, "two motors: controller put aside: silent");
        SDL_CloseGamepad(p.g);
    }
    SDL_Quit();
    std::printf("\n%s\n", g_bad ? "FAILED" : "all passed");
    return g_bad;
}
