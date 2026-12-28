// Drives haptics.cpp on SDL's virtual controllers (no hardware, no game) and checks what a Switch Pro Controller that takes
// HD Rumble packets, one that refuses them (joined Joy-Cons, Switch 2) and a plain pad are sent while riding, and that they stop.
#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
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

// What a hand gets: the drive through the motor's own inertia (weights take 45 / 70 ms to follow). Every 10 ms.
struct Hand {
    std::vector<float> big, small;
    void Make(const std::vector<Plain>& sent, Uint64 from, Uint64 to) {
        float b = 0, s = 0, db = 0, ds = 0;
        size_t i = 0;
        for (Uint64 t = from; t < to; ++t) {
            for (; i < sent.size() && sent[i].at <= t; ++i) { db = sent[i].low / 65535.0f; ds = sent[i].high / 65535.0f; }
            b += (db - b) / 70; s += (ds - s) / 45;
            if ((t - from) % 10 == 0) { big.push_back(b); small.push_back(s); }
        }
    }
    // how much it swings within a second, against its mean (median over the seconds): 0 = a flat hum
    static float Swing(const std::vector<float>& v) {
        std::vector<float> r;
        for (size_t a = 50; a + 100 <= v.size(); a += 50) {
            const auto [lo, hi] = std::minmax_element(v.begin() + a, v.begin() + a + 100);
            float m = 0; for (size_t i = a; i < a + 100; ++i) m += v[i] / 100;
            if (m > 0.02f) r.push_back((*hi - *lo) / m);
        }
        if (r.empty()) return 0;
        std::nth_element(r.begin(), r.begin() + r.size() / 2, r.end());
        return r[r.size() / 2];
    }
    static float Mean(const std::vector<float>& v) { float m = 0; for (float x : v) m += x / v.size(); return m; }
};

// haptics_test replay <BetterMTX-feel.csv> <from s> <to s>: a recorded ride (test option feel) on an Xbox 360 pad
int Replay(const char* file, int from, int to) {
    FILE* f = std::fopen(file, "r");
    if (!f) return 1;
    struct Row { int ms; HapticInputs in; };
    std::vector<Row> rows;
    char line[256];
    std::fgets(line, sizeof line, f);
    while (std::fgets(line, sizeof line, f)) {
        Row r{}; int riding = 0, air = 0; float revs = 0;
        HapticInputs& n = r.in;
        if (std::sscanf(line, "%d,%f,%f,%d,%f,%f,%d,%f,%f,%f,%f,%f,%f,%f", &r.ms, &n.throttle, &n.brake, &riding, &revs, &n.speed, &air, &n.rough[0], &n.rough[1], &n.bump[0], &n.bump[1], &n.slide[0], &n.slide[1], &n.landing) != 14) continue;
        n.onBike = n.terrainValid = riding; n.inAir = air; n.revs = 0.8f;   // the pitch the players' logs show all ride long
        if (r.ms >= from * 1000 && r.ms < to * 1000) rows.push_back(r);
    }
    std::fclose(f);
    Pad p;
    if (rows.empty() || !p.Open(false)) return 1;
    const Uint64 t0 = SDL_GetTicks();
    for (const Row& r : rows) {
        while (SDL_GetTicks() - t0 < (Uint64)(r.ms - rows[0].ms)) SDL_Delay(1);
        HapticsUpdate(p.g, PadKind::Xbox, r.in, p.out);
        SDL_UpdateGamepads();
    }
    Hand h;
    h.Make(p.plain, t0, SDL_GetTicks());
    std::printf("replay %d to %d s: big mean %.0f%%, swings %.0f%% of it | small mean %.0f%%, swings %.0f%% | %zu sent\n  each second (big/small):", from, to, 100 * h.Mean(h.big), 100 * h.Swing(h.big), 100 * h.Mean(h.small), 100 * h.Swing(h.small), p.plain.size());
    for (size_t i = 0; i < h.big.size(); i += 25) std::printf(" %.0f/%.0f", 100 * h.big[i], 100 * h.small[i]);
    std::printf("\n");
    SDL_CloseGamepad(p.g);
    return 0;
}

int main(int argc, char** argv) {
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (!SDL_Init(SDL_INIT_GAMEPAD)) { std::printf("SDL_Init: %s\n", SDL_GetError()); return 1; }
    if (argc == 5 && !std::strcmp(argv[1], "replay")) return Replay(argv[2], std::atoi(argv[3]), std::atoi(argv[4]));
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
        // a ride of ms milliseconds, speed by time; returns the means a hand gets, and the swings
        struct Got { float big, small, swingBig, swingSmall; };
        auto ride = [&](const char* what, HapticInputs in, int ms, auto speed) {
            p.plain.clear();
            const Uint64 t0 = SDL_GetTicks();
            for (Uint64 t; (t = SDL_GetTicks() - t0) < (Uint64)ms;) { in.speed = speed(t / 1000.0f); HapticsUpdate(p.g, k, in, p.out); SDL_UpdateGamepads(); SDL_Delay(4); }
            Hand h;
            h.Make(p.plain, t0, t0 + ms);
            const Got g{h.Mean(h.big), h.Mean(h.small), h.Swing(h.big), h.Swing(h.small)};
            std::printf("      %-24s big %2.0f%% (swings %3.0f%% of it)  small %2.0f%% (swings %3.0f%%)\n", what, 100 * g.big, 100 * g.swingBig, 100 * g.small, 100 * g.swingSmall);
            return g;
        };
        auto at = [](float v) { return [v](float) { return v; }; };
        HapticInputs stand = still, third = gas, stop = brake, air = gas, clutch = gas;
        stand.speed = 0; third.throttle = 0.35f; stop.speed = 0; air.inAir = true; clutch.clutch = 1;
        p.Run(k, stand, 300);
        Check(p.plain.empty() && !p.out.low && !p.out.high, "two motors: nothing at idle, IdleBuzz or not");
        const Got steady = ride("full gas, 41 km/h", gas, 3000, at(11.5f));
        Check(steady.swingBig > 0.5f && steady.swingSmall > 0.35f, "two motors: gas held at one speed is no flat hum");
        const Got slow = ride("full gas, 11 km/h", gas, 2000, at(3.0f));
        Check(steady.small > 1.3f * slow.small, "two motors: the small one's buzz grows with the revs");
        const Got part = ride("a third gas, 41 km/h", third, 2000, at(11.5f));
        Check(steady.small > 1.3f * part.small && steady.big > 1.2f * part.big, "two motors: more gas, more of both");
        Check(part.swingBig > 0.5f && part.swingSmall > 0.35f, "two motors: a light pull is no flat hum either");
        p.Run(k, stand, 600);
        p.out.feel = {};
        const Got pull = ride("0 to 115 km/h in 5 s", gas, 5000, [](float t) { return 6.4f * t; });
        Check(p.out.feel.shifts == 4 && p.out.feel.gear == 4, "two motors: through all five gears");
        Check(pull.big > 1.3f * steady.big, "two motors: the big one leans in while the engine pulls");
        const Got fly = ride("in the air, full gas", air, 1500, at(15.0f));
        Check(fly.small > 2 * fly.big, "two motors: in the air the freed wheel buzzes, no load");
        p.Run(k, clutch, 200);
        Check(!p.out.low && !p.out.high, "two motors: clutch pulled: nothing");
        p.Run(k, gas, 300);
        p.Run(k, still, 300);
        Check(p.PlainOff() && !p.out.low && !p.out.high, "two motors: silent once the gas is let go");
        p.Run(k, stop, 300);
        Check(p.plain.empty() && !p.out.low && !p.out.high, "two motors: brake held while standing: nothing");
        ride("brake, 54 km/h", brake, 700, at(15.0f));
        Check(p.PlainOn(), "two motors: braking is felt");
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
