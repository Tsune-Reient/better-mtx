// Joy-Con 2 without the hardware: the formats against the protocol notes and SDL's encoding, and made-up reports all the way to
// an SDL gamepad. Then a few seconds of the real Bluetooth search (it only connects to a Joy-Con 2 in sync mode).
#include <windows.h>

#include <cstdio>
#include <cstring>

#include "../src/joycon2.h"
#include "../src/log.h"

static int g_bad = 0;
static void Check(bool ok, const char* what) { std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what); if (!ok) ++g_bad; }

static void Send(int side, uint32_t buttons, int x, int y) {
    uint8_t r[63] = {};
    r[4] = (uint8_t)buttons; r[5] = (uint8_t)(buttons >> 8); r[6] = (uint8_t)(buttons >> 16);
    uint8_t* p = r + (side ? 0x0D : 0x0A);
    p[0] = (uint8_t)x; p[1] = (uint8_t)(x >> 8 | (y & 15) << 4); p[2] = (uint8_t)(y >> 4);
    JoyCon2Report(side, r, sizeof r);
}

int main(int argc, char** argv) {
    LogInit(argc > 1 ? argv[1] : "joycon2_test.log");
    uint8_t ad[24] = {0x01, 0x00, 0x03, 0x7e, 0x05, 0x67, 0x20, 0x00, 0x01, 0x00, 0, 0, 0, 0, 0, 0, 0x0f};
    Check(JoyCon2Side(ad, sizeof ad) == 0, "left one in sync mode");
    ad[5] = 0x66;
    Check(JoyCon2Side(ad, sizeof ad) == 1, "right one in sync mode");
    ad[10] = 0x5f;
    Check(JoyCon2Side(ad, sizeof ad) == -1, "one calling its own console: left alone");
    ad[10] = 0; ad[5] = 0x69;
    Check(JoyCon2Side(ad, sizeof ad) == -1 && JoyCon2Side(ad, 5) == -1, "another controller, a short advertisement: left alone");

    uint8_t m[42];
    JoyCon2Encode({{0, 1}, {0, 1}}, 0x23, m);   // SDL: EncodeHDRumble(0x187, 29000, 0x112, 29000)
    const uint8_t want[7] = {0x00, 0x53, 0x87, 0x15, 0x27, 0x51, 0x71};
    std::printf("      full strength: %02X %02X %02X %02X %02X %02X %02X\n", m[0], m[1], m[2], m[3], m[4], m[5], m[6]);
    Check(!std::memcmp(m, want, 7), "vibration packed as SDL packs it, at SDL's limit");

    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (!SDL_Init(SDL_INIT_GAMEPAD)) { std::printf("SDL_Init: %s\n", SDL_GetError()); return 1; }
    JoyCon2Tick();
    JoyCon2Link(0, true);
    JoyCon2Tick();
    Check(!JoyCon2IsOurs(0), "one half alone: no controller yet");
    JoyCon2Link(1, true);
    Send(0, 0, 2100, 1990);
    Send(1, 0, 2000, 2060);
    JoyCon2Tick();
    SDL_Gamepad* g = nullptr;
    int added = 0;
    SDL_Event e;
    while (SDL_PollEvent(&e)) if (e.type == SDL_EVENT_GAMEPAD_ADDED && JoyCon2IsOurs(e.gdevice.which)) { ++added; g = SDL_OpenGamepad(e.gdevice.which); }
    Check(added == 1 && g, "both halves: one controller");
    if (!g) return 1;
    auto btn = [&](SDL_GamepadButton b) { return SDL_GetGamepadButton(g, b); };
    auto axis = [&](SDL_GamepadAxis a) { return (int)SDL_GetGamepadAxis(g, a); };
    SDL_UpdateGamepads();
    bool any = false;
    for (int i = 0; i < SDL_GAMEPAD_BUTTON_COUNT; ++i) any |= btn((SDL_GamepadButton)i);
    for (int i = 0; i < SDL_GAMEPAD_AXIS_COUNT; ++i) any |= std::abs(axis((SDL_GamepadAxis)i)) > 300;
    Check(!any, "at rest: nothing pressed, sticks centred, triggers at 0");
    static const struct { int side; uint32_t bit; SDL_GamepadButton to; const char* name; } kB[] = {
        {1, 0x01, SDL_GAMEPAD_BUTTON_WEST, "Y"}, {1, 0x02, SDL_GAMEPAD_BUTTON_NORTH, "X"}, {1, 0x04, SDL_GAMEPAD_BUTTON_SOUTH, "B"},
        {1, 0x08, SDL_GAMEPAD_BUTTON_EAST, "A"}, {1, 0x40, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, "R"}, {1, 0x0200, SDL_GAMEPAD_BUTTON_START, "+"},
        {1, 0x0400, SDL_GAMEPAD_BUTTON_RIGHT_STICK, "right stick"}, {1, 0x1000, SDL_GAMEPAD_BUTTON_GUIDE, "Home"},
        {0, 0x0100, SDL_GAMEPAD_BUTTON_BACK, "-"}, {0, 0x0800, SDL_GAMEPAD_BUTTON_LEFT_STICK, "left stick"},
        {0, 0x010000, SDL_GAMEPAD_BUTTON_DPAD_DOWN, "down"}, {0, 0x020000, SDL_GAMEPAD_BUTTON_DPAD_UP, "up"},
        {0, 0x040000, SDL_GAMEPAD_BUTTON_DPAD_RIGHT, "right"}, {0, 0x080000, SDL_GAMEPAD_BUTTON_DPAD_LEFT, "left"},
        {0, 0x400000, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, "L"}};
    int wrong = 0;
    for (const auto& b : kB) {
        Send(b.side, b.bit, b.side ? 2000 : 2100, b.side ? 2060 : 1990);
        SDL_UpdateGamepads();
        int down = 0;
        for (int i = 0; i < SDL_GAMEPAD_BUTTON_COUNT; ++i) down += btn((SDL_GamepadButton)i);
        if (!btn(b.to) || down != 1) { ++wrong; std::printf("      %s: wrong (%d down)\n", b.name, down); }
        Send(b.side, 0, b.side ? 2000 : 2100, b.side ? 2060 : 1990);
    }
    Check(!wrong, "every button arrives as itself and alone");
    Send(0, 0x800000, 2100, 1990);
    SDL_UpdateGamepads();
    const bool zl = axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > 32000 && axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) == 0;
    Send(0, 0, 2100, 1990); Send(1, 0x80, 2000, 2060);
    SDL_UpdateGamepads();
    Check(zl && axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 32000 && axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER) == 0, "ZL and ZR: full pull of their trigger");
    Send(0, 0, 3700, 1990); Send(1, 0, 2000, 3700);
    SDL_UpdateGamepads();
    Check(axis(SDL_GAMEPAD_AXIS_LEFTX) > 32000 && std::abs(axis(SDL_GAMEPAD_AXIS_LEFTY)) < 300 && axis(SDL_GAMEPAD_AXIS_RIGHTY) < -32000,
          "sticks: left to the right, right one up");
    auto sink = JoyCon2Rumble();
    HdGrip w[2];
    Check(sink->Send({{200, 0.5f}, {}}, {}) && JoyCon2Wanted(w) && w[0].hi.amp == 0.5f && sink->Send({}, {}) && !JoyCon2Wanted(w), "vibration handed over, and stopped");
    JoyCon2Link(1, false);
    JoyCon2Tick();
    bool removed = false;
    while (SDL_PollEvent(&e)) removed |= e.type == SDL_EVENT_GAMEPAD_REMOVED;
    Check(removed && !sink->Send({}, {}), "one half gone: the controller goes");
    SDL_CloseGamepad(g);
    JoyCon2Link(0, false);

    const ULONGLONG t = GetTickCount64();
    JoyCon2Start();
    Sleep(3000);
    const ULONGLONG s = GetTickCount64();
    JoyCon2Stop();
    std::printf("      real search ran %llu ms, stopped in %llu ms\n", s - t, GetTickCount64() - s);
    Check(GetTickCount64() - s < 1400, "the search stops when asked");
    SDL_Quit();
    LogFlush();
    std::printf("\n%s\n", g_bad ? "FAILED" : "all passed");
    return g_bad;
}
