// With a real controller connected: held by "another program" (this test, exclusively), is that noticed, and does SDL find it
// again once it is let go? lock_test. Only opens and closes the device; sends nothing.
#include <windows.h>
#include <SDL3/SDL.h>
#include <cstdio>
#include "../src/mapper_scan.h"
#include "../src/sdl_rescan.h"
static int Pads(int ms) {
    int n = 0;
    for (const Uint64 end = SDL_GetTicks() + ms; SDL_GetTicks() < end; SDL_Delay(20)) { SDL_Event e; while (SDL_PollEvent(&e)) {} SDL_free(SDL_GetGamepads(&n)); }
    return n;
}
int main() {
    std::wstring path;
    std::printf("held by someone else before the test: %d\n", MapperPadHeld(&path));
    if (path.empty()) { std::printf("no HID game controller connected\n"); return 2; }
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) { std::printf("could not hold it: error %lu\n", GetLastError()); return 2; }
    const bool held = MapperPadHeld();
    if (!SDL_Init(SDL_INIT_GAMEPAD)) return 1;
    const int while_ = Pads(1500);
    CloseHandle(h);
    const bool after = MapperPadHeld();
    const int alone = Pads(3000);
    SdlLookAgain();
    const int again = Pads(2500);
    std::printf("held: noticed %d, SDL sees %d controllers\nlet go: still held %d, SDL sees %d by itself after 3 s, %d after looking again\n", held, while_, after, alone, again);
    SDL_Quit();
    const bool ok = held && !while_ && !after && again > 0;
    std::printf("%s\n", ok ? "passed" : "FAILED");
    return !ok;
}
