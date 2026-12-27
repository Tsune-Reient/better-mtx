// The secret code (see konami.h).
#include "konami.h"

#include <windows.h>

#include "keys.h"
#include "log.h"
#include "pads.h"
#include "photo_engine.h"

namespace {
enum { kU = 1, kD = 2, kL = 4, kR = 8, kB = 16, kA = 32, kS = 64 };
constexpr uint32_t kCode[] = {kU, kU, kD, kD, kL, kR, kL, kR, kB, kA, kS};
constexpr int kLen = sizeof kCode / sizeof *kCode;

uint32_t Held() {
    static const struct { int vb, key; uint32_t bit; } k[] = {{VBTN_DUP, VK_UP, kU}, {VBTN_DDOWN, VK_DOWN, kD}, {VBTN_DLEFT, VK_LEFT, kL}, {VBTN_DRIGHT, VK_RIGHT, kR},
        {VBTN_B, 'B', kB}, {VBTN_A, 'A', kA}, {VBTN_START, VK_RETURN, kS}};
    const PadState s = PadsGet(0);
    uint32_t h = 0;
    for (const auto& x : k) if ((s.connected && (s.buttons >> x.vb & 1)) || KeyHeld(x.key)) h |= x.bit;
    return h;
}
}  // namespace

void KonamiTick(uint8_t* pad) {
    static uint32_t was = 0;
    static int at = 0;
    static DWORD last = 0;
    static bool quiet = false;   // the code's own B, A and Start don't reach the menu behind it, until they are let go
    const uint32_t held = Held(), pressed = held & ~was;
    was = held;
    if (at && GetTickCount() - last > 2500) at = 0;
    if (pressed) {
        last = GetTickCount();
        if (pressed == kCode[at]) ++at;
        else at = pressed == kU ? (at == 2 ? 2 : 1) : 0;   // up three times: the last two count
        if (at > 8) quiet = true;
        if (at == kLen) {
            at = 0;
            Log("secret code: everything unlocked until the game is closed%s", EngineScripts16() ? "" : " - not possible, run Setup (menu scripts missing)");
            if (EngineScripts16()) EngineRunScript("mtxe_konami");
        }
    }
    if (!quiet) return;
    if (!(held & (kB | kA | kS))) { quiet = false; return; }
    pad[0x1E] |= 1 << 3;                 // Start
    pad[0x1F] |= 1 << 5 | 1 << 6;        // Circle, Cross
    pad[0x29] = pad[0x2A] = 0;
    pad[0xED] = 0;
    if (pad[0x1E] == 0xFF && pad[0x1F] == 0xFF) pad[0xEC] = 0;
}
