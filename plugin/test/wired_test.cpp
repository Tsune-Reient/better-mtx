// A DualSense on the cable, measured with its own accelerometer: at rest, plain rumble as the game sends it, the HD haptics waveform.
//   wired_test          three short shakes (about 1 s each)
//   wired_test chime    also a short two-tone chime on its speaker
#include <SDL3/SDL.h>
#include <windows.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

#include "../src/audio_hook.h"
#include "../src/config.h"
#include "../src/ds5_haptics.h"
#include "../src/log.h"

Config g_cfg;
static volatile bool g_chime = false;
int AudioMixSpeaker(float* out, int n, const SpeakerRouting&) {
    static double t = 0;
    for (int i = 0; i < n; ++i) {
        out[i] = 0;
        if (!g_chime || t > 0.8) continue;
        out[i] = (float)(0.35 * std::exp(-6 * std::fmod(t, 0.4)) * std::sin(2 * 3.14159265 * (t < 0.4 ? 880 : 1320) * t));
        t += 1.0 / 32000;
    }
    return g_chime && t <= 0.8;
}

static float Shake(int ms) {   // how much the accelerometer moves about its own mean, m/s^2
    double s[3] = {}, q[3] = {};
    int n = 0;
    const Uint64 end = SDL_GetTicks() + ms;
    SDL_Event e;
    while (SDL_PollEvent(&e)) {}
    while (SDL_GetTicks() < end) {
        while (SDL_PollEvent(&e))
            if (e.type == SDL_EVENT_GAMEPAD_SENSOR_UPDATE && e.gsensor.sensor == SDL_SENSOR_ACCEL) {
                for (int i = 0; i < 3; ++i) { s[i] += e.gsensor.data[i]; q[i] += e.gsensor.data[i] * e.gsensor.data[i]; }
                ++n;
            }
        SDL_Delay(1);
    }
    if (!n) return -1;
    double v = 0;
    for (int i = 0; i < 3; ++i) v += q[i] / n - (s[i] / n) * (s[i] / n);
    std::printf("   (%d samples)\n", n);
    return (float)std::sqrt(v > 0 ? v : 0);
}

int main(int argc, char** argv) {
    char dir[MAX_PATH];
    GetCurrentDirectoryA(MAX_PATH, dir);
    LogInit(std::string(dir) + "\\wired_test.log");
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (!SDL_Init(SDL_INIT_GAMEPAD)) return 1;
    SDL_Gamepad* pad = nullptr;
    int count = 0;
    SDL_JoystickID* ids = SDL_GetGamepads(&count);
    for (int i = 0; i < count && !pad; ++i)
        if (SDL_GetGamepadTypeForID(ids[i]) == SDL_GAMEPAD_TYPE_PS5) pad = SDL_OpenGamepad(ids[i]);
    if (!pad) { std::puts("no DualSense"); return 1; }
    std::printf("%s, %s\n", SDL_GetGamepadName(pad), SDL_GetGamepadConnectionState(pad) == SDL_JOYSTICK_CONNECTION_WIRED ? "cable" : "wireless");
    SDL_SetGamepadSensorEnabled(pad, SDL_SENSOR_ACCEL, true);
    SDL_Delay(300);
    std::printf("at rest: %.3f\n", Shake(500));
    // riding at half throttle: about what haptics.cpp gives the motors (light 0.13, heavy 0.08) and the waveform
    SDL_RumbleGamepad(pad, (Uint16)(0.08f * 65535), (Uint16)(0.13f * 65535), 1200);
    SDL_Delay(200);
    std::printf("plain rumble, riding: %.3f\n", Shake(800));
    SDL_RumbleGamepad(pad, 0, 0, 0);
    Ds5HapticsStart();
    for (int i = 0; i < 100 && !Ds5HapticsLive(); ++i) SDL_Delay(50);
    std::printf("waveform live: %d\n", Ds5HapticsLive());
    std::printf("waveform running, silent: %.3f\n", Shake(400));
    Ds5HapticFeed f;
    f.engine = 0.35f; f.revs = 0.5f; f.gripLight = 0.13f; f.gripHeavy = 0.08f; f.speed = 0.6f; f.gasTex = 0.2f; f.brakeTex = 0.2f;
    Ds5HapticsFeed(f);
    SDL_Delay(200);
    std::printf("waveform, riding: %.3f\n", Shake(800));
    Ds5HapticsFeed({});
    if (argc > 1 && !std::strcmp(argv[1], "chime")) { g_chime = true; SDL_Delay(1100); }
    SDL_Delay(200);
    Ds5HapticsStop();
    SDL_CloseGamepad(pad);
    SDL_Quit();
    std::puts("done");
    return 0;
}