// Steam Controller vibration (steam_haptics.cpp) through haptics.cpp on SDL's virtual controllers: what each model is sent.
#include <SDL3/SDL.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>
#include "../src/config.h"
#include "../src/ds5_haptics.h"
#include "../src/haptics.h"
#include "../src/steam_haptics.h"
Config g_cfg;
bool GameInFrontEnd() { return false; }
bool GameMenuOpen() { return false; }
bool GameInPaddock() { return false; }
void SpeakerSetLightbar(unsigned) {}
void Ds5HapticsFeed(const Ds5HapticFeed&) {}
bool Ds5HapticsLive() { return false; }
static int g_bad = 0;
static void Check(bool ok, const char* what) { std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what); if (!ok) ++g_bad; }
struct Pulse { Uint64 at; std::vector<Uint8> b; int side() const { return b[3]; } int on() const { return b[4] | b[5] << 8; } int period() const { return on() + (b[6] | b[7] << 8); } int count() const { return b[8] | b[9] << 8; } };
struct Rumble { Uint16 l, r; };
struct Pad {
    std::vector<Pulse> pulses; std::vector<Rumble> rumbles; SDL_Gamepad* g = nullptr; HapticOutput out;
    static bool SDLCALL Effect(void* u, const void* d, int n) { if (n != 65) return SDL_Unsupported(); auto* b = (const Uint8*)d; ((Pad*)u)->pulses.push_back({SDL_GetTicks(), {b, b + n}}); return true; }
    static bool SDLCALL Rum(void* u, Uint16 l, Uint16 r) { ((Pad*)u)->rumbles.push_back({l, r}); return true; }
    bool Open(SteamModel m) {
        SDL_VirtualJoystickDesc d; SDL_INIT_INTERFACE(&d);
        d.type = SDL_JOYSTICK_TYPE_GAMEPAD; d.naxes = SDL_GAMEPAD_AXIS_COUNT; d.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        d.name = "test"; d.userdata = this; d.SendEffect = Effect; d.Rumble = Rum;
        const SDL_JoystickID id = SDL_AttachVirtualJoystick(&d);
        g = id ? SDL_OpenGamepad(id) : nullptr;
        if (g) out.hd = std::make_shared<SteamHaptics>(g, m, false);
        return g != nullptr;
    }
    void Run(HapticInputs in, int ms) {
        pulses.clear(); rumbles.clear();
        for (const Uint64 end = SDL_GetTicks() + ms; SDL_GetTicks() < end; in.landing = 0) { HapticsUpdate(g, PadKind::Other, in, out); SDL_UpdateGamepads(); SDL_Delay(4); }
    }
    int Sent(int side) const { return (int)std::count_if(pulses.begin(), pulses.end(), [&](const Pulse& p) { return p.side() == side; }); }
};
int main() {
    if (!SDL_Init(SDL_INIT_GAMEPAD)) return 1;
    g_cfg.engineIdle = 0;
    HapticInputs idle, still, gas, high, brake, crash;
    still.onBike = still.terrainValid = true; still.speed = 15;
    gas = brake = crash = still; gas.throttle = 1; gas.revs = 0.2f; high = gas; high.revs = 1; brake.brake = 1; crash.rumbleBig = 1;
    Check(SteamModelOf(0x28DE, 0x1142) == SteamModel::Old && SteamModelOf(0x28DE, 0x1303) == SteamModel::New && SteamModelOf(0x28DE, 0x11FF) == SteamModel::None && SteamModelOf(0x045E, 0x1102) == SteamModel::None, "models by their ids");
    const SteamPulse p = SteamPulses({100, 1}, 60);
    Check(p.on == 4000 && p.on + p.off == 10000 && p.count == 6, "100 Hz for 60 ms: 6 pulses, 10 ms apart");
    Check(SteamPulses({100, 0.1f}, 60).on == 400 && !SteamPulses({100, 0}, 60).count, "weaker: shorter pulses; silent: none");
    const auto n = SteamNewReport(false, p);
    Check(n.size() == 8 && n[0] == 0x81 && n[1] == 1 && (n[2] | n[3] << 8) == 4000 && n[6] == 6, "2026: pulse report, left = 1");
    {
        Pad o; if (!o.Open(SteamModel::Old)) return 1;
        o.Run(gas, 600);
        Check(o.Sent(0) >= 7 && !o.Sent(1) && o.pulses[0].b[0] == 0 && o.pulses[0].b[1] == 0x8F && o.pulses[0].b[2] == 8, "2015: gas: engine on the right pad only");
        const int slow = o.pulses.empty() ? 0 : o.pulses.back().period();
        bool overlap = false;
        for (size_t i = 1; i < o.pulses.size(); ++i) overlap |= (int)(o.pulses[i].at - o.pulses[i - 1].at) < 59;
        std::printf("      %d trains in 600 ms, period %d us, %d pulses\n", o.Sent(0), slow, o.pulses.empty() ? 0 : o.pulses.back().count());
        Check(!overlap, "2015: a train is only sent when the last one has ended");
        o.Run(high, 300);
        Check(!o.pulses.empty() && o.pulses.back().period() < slow, "2015: the pitch rises with the revs");
        o.Run(brake, 300);
        Check(o.Sent(1) >= 3 && !o.Sent(0), "2015: brake: left pad only");
        o.Run(crash, 400);
        Check(o.Sent(1) >= 2 && o.Sent(0) >= 2, "2015: the game's own rumble: both pads");
        o.Run(idle, 300);
        Check(o.pulses.empty(), "2015: paused: nothing sent");
        SDL_CloseGamepad(o.g);
    }
    {
        Pad o; if (!o.Open(SteamModel::New)) return 1;
        o.Run(gas, 300);
        Check(!o.rumbles.empty() && o.rumbles.back().r > 3000 && !o.rumbles.back().l && o.pulses.empty(), "2026: gas: right grip only");
        o.Run(brake, 300);
        Check(!o.rumbles.empty() && o.rumbles.back().l > 3000 && !o.rumbles.back().r, "2026: brake: left grip only");
        o.Run(idle, 400);
        Check(!o.rumbles.empty() && !o.rumbles.back().l && !o.rumbles.back().r, "2026: paused: stopped");
        SDL_CloseGamepad(o.g);
    }
    SDL_Quit();
    std::printf("\n%s\n", g_bad ? "FAILED" : "all passed");
    return g_bad;
}
