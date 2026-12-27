// Mouse in the menus (1.6; user 2026-12-26: "mouse browse support"). The PC version has no mouse input at all.
//  * The game's menus are screen elements: the alias current_menu is the open list, its children are the items. Looked up
//    by id each frame (0x4209C0), never kept.
//  * Selecting: the menu gets the game's own unfocus / focus events (script mtxe_mouse_focus, tools\menu_settings.py), as
//    its skip-to-first / last scripts do, so sounds, colours and the remembered item work as with the controller.
//  * Choosing, back, left / right and the wheel go in as controller presses (patches.cpp), so every menu script runs as
//    it would for a button.
//  * Element positions are in the menus' 640 x 448 (measured in photos: the whole picture's height is 448); the pointer is taken back through the 4:3 squeeze (brightness.cpp).
#include "mouse.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <vector>

#include "camera.h"
#include "config.h"
#include "discord.h"
#include "display.h"
#include "keys.h"
#include "log.h"
#include "mapper.h"
#include "pads.h"
#include "patches.h"
#include "photo_engine.h"
#include "photo_mode.h"
#include "test.h"

namespace {

uint32_t Crc(const char* s) {
    uint32_t c = 0xFFFFFFFFu;
    for (; *s; ++s) {
        c ^= (uint8_t)tolower((unsigned char)*s);
        for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1)));
    }
    return c;
}

constexpr float kMenuH = 448.0f;

// ---- screen elements ----------------------------------------------------------------------------------------
using Find_t = uint8_t*(__fastcall*)(void* registry, void* edx, uint32_t id);
uint8_t* Find(uint32_t id) {
    void* reg = *(void**)0x66F688;
    return reg && id ? ((Find_t)0x4209C0)(reg, nullptr, id) : nullptr;
}
uint32_t Id(const uint8_t* e) { return *(const uint32_t*)(e + 0x14); }
uint8_t* Child(const uint8_t* e) { return *(uint8_t* const*)(e + 0x4C); }
uint8_t* Next(const uint8_t* e) { return *(uint8_t* const*)(e + 0x58); }
float Fl(const uint8_t* e, int o) { return *(const float*)(e + o); }

struct Box {
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    bool ok() const { return x1 > x0 && y1 > y0; }
    bool has(float x, float y) const { return ok() && x >= x0 && x < x1 && y >= y0 && y < y1; }
    void add(const Box& b) {
        if (!b.ok()) return;
        x0 = std::min(x0, b.x0); y0 = std::min(y0, b.y0); x1 = std::max(x1, b.x1); y1 = std::max(y1, b.y1);
    }
};
// On screen: top left +0x120, scale +0x128 (with all its parents'; +0xD0 / +0x98 are within the parent), size +0x148.
Box Own(const uint8_t* e) {
    Box b;
    const float x = Fl(e, 0x120), y = Fl(e, 0x124), w = Fl(e, 0x148) * Fl(e, 0x128), h = Fl(e, 0x14C) * Fl(e, 0x12C);
    if (std::isfinite(x) && std::isfinite(y) && w > 0.5f && h > 0.5f && w < 2000 && h < 2000) b = {x, y, x + w, y + h};
    return b;
}
// The element with everything in it (an item's own container has no size: its label, icon and option box do).
Box Whole(const uint8_t* e, int depth = 0) {
    Box b = Own(e);
    int n = 0;
    if (depth < 6)
        for (const uint8_t* c = Child(e); c && n < 64; c = Next(c), ++n) b.add(Whole(c, depth + 1));
    return b;
}

// An item's option box: a part that holds a row of its own (the value and its two arrows).
bool OptionBox(const uint8_t* part, Box& out) {
    int n = 0;
    for (const uint8_t* c = Child(part); c && n < 8; c = Next(c), ++n)
        if (const uint8_t* g = Child(c); g && Next(g) && Next(Next(g))) { out = Whole(part); return out.ok(); }
    return false;
}

// ---- background test: menu=N --------------------------------------------------------------------------------
void Dump(const uint8_t* e, int depth, int& left) {
    if (!e || depth > 6 || left-- <= 0) return;
    char hex[8 * 9 + 1];
    for (int i = 0; i < 8; ++i) sprintf_s(hex + i * 9, 10, " %08X", *(const uint32_t*)(e + 0x18 + i * 4));
    Log("menu test: %*s%08X vt %08X pos %.1f %.1f size %.1f x %.1f scale %.2f %.2f |%s", depth * 2, "", Id(e), *(const uint32_t*)e,
        Fl(e, 0x120), Fl(e, 0x124), Fl(e, 0x148), Fl(e, 0x14C), Fl(e, 0x128), Fl(e, 0x12C), hex);
    int n = 0;
    for (const uint8_t* c = Child(e); c && n < 32; c = Next(c), ++n) Dump(c, depth + 1, left);
}
void DumpMenu(const char* what) {
    uint8_t* m = Find(Crc("current_menu"));
    Log("menu test: --- %s: current_menu %p", what, m);
    int left = 90;
    if (m) Dump(m, 0, left);
}

void Press(uint32_t m);
bool g_testMouse = false;
float g_testU = 0, g_testV = 0;
int g_testL = 0, g_testR = 0;

// do=: buttons, photos and scripts at given times
void TestDoStep() {
    static const char* p = g_test.script;
    static DWORD until = 0;
    if (until && GetTickCount() >= until) { until = 0; g_test.extraButtons = 0; }
    static float orbit[3] = {};   // o ANGLE:DISTANCE:HEIGHT: seen from there, going with the rider (0 = from behind, 90 = his right side); o alone: the ride's camera again
    static bool orbiting = false;
    float rp[3], rv[3];
    if (orbiting && CameraRiderPos(rp)) {
        static float head = 0;
        if (CameraRiderVelocity(rv) && std::hypot(rv[0], rv[2]) > 60) head = std::atan2(-rv[0], rv[2]);
        CamPose c;
        const float yaw = head - orbit[0] / 57.29578f;
        c.pos[0] = rp[0] + std::sin(yaw) * orbit[1]; c.pos[1] = rp[1] + orbit[2]; c.pos[2] = rp[2] - std::cos(yaw) * orbit[1];
        c.yaw = yaw; c.pitch = std::atan2(24.0f - orbit[2], orbit[1]); c.hfov = 72;
        CameraSetOverride(&c);
    }
    if (!*p) return;
    char* e = nullptr;
    const float at = std::strtof(p, &e);
    if (e == p) { p = ""; return; }
    if ((GetTickCount() - g_test.t0) / 1000.0f < at) return;
    const char k = *e++;
    const char* end = std::strchr(e, '/');
    char arg[64] = {};
    strncpy_s(arg, e, end ? std::min<size_t>(end - e, 63) : 63);
    static const struct { char k; int b; } kKeys[] = {{'S', VBTN_START}, {'u', VBTN_DUP}, {'d', VBTN_DDOWN}, {'l', VBTN_DLEFT}, {'r', VBTN_DRIGHT},
                                                     {'a', VBTN_A}, {'b', VBTN_B}, {'x', VBTN_X}, {'y', VBTN_Y}};
    for (const auto& q : kKeys) if (q.k == k) { g_test.extraButtons = 1u << q.b; until = GetTickCount() + 110; }
    if (k == 'G' || k == 'g') g_test.holdRt = k == 'G' ? 1.0f : 0.0f;
    if (k == 'p') { static char name[80]; strcpy_s(name, *arg ? arg : "do"); TestPhotoFolder(); g_test.shot = name; g_test.uiDump = true; }
    if (k == '!') EngineRunScript(arg);
    if (k == 'o') { orbiting = std::sscanf(arg, "%f:%f:%f", &orbit[0], &orbit[1], &orbit[2]) == 3; if (!orbiting) CameraSetOverride(nullptr); }
    if (k == 'v') {   // v X:Y:Z:YAW:PITCH: seen from there (yaw 0 looks along +z, 90 along -x)
        CamPose c;
        float yaw = 0, pitch = 0;
        orbiting = false;
        if (std::sscanf(arg, "%f:%f:%f:%f:%f", &c.pos[0], &c.pos[1], &c.pos[2], &yaw, &pitch) >= 4) { c.yaw = yaw / 57.29578f; c.pitch = pitch / 57.29578f; c.hfov = 72; CameraSetOverride(&c); }
        else CameraSetOverride(nullptr);
    }
    if (k == 'c') CameraSetRideIndex(std::atoi(arg));
    if (k == 'q') g_test.guardStep = std::atoi(arg);   // qN: the 60 fps guard held at that step
    if (k == 'm') g_test.mud = (float)std::atof(arg);
    if (k == 's') g_test.surface = std::atoi(arg);
    if (k == '#') g_test.off = std::strtoul(arg, nullptr, 0);
    Log("test do: %.1f %c %s", at, k, arg);
    p = end ? end + 1 : "";
}
void TestMenuStep() {
    static DWORD t0 = GetTickCount();
    static int step = 0;
    const float t = (GetTickCount() - t0) / 1000.0f - g_test.menuAt;
    struct S { float at; const char* script; const char* shot; };
    static const S kSteps[] = {
        {0.0f, "mtxe_create_menu", nullptr}, {2.0f, nullptr, "Better MTX page"},
        {2.5f, "mtxe_create_menu_display", nullptr}, {4.0f, nullptr, "Display"},
        {4.5f, "mtxe_create_menu_advanced", nullptr}, {6.0f, nullptr, "Advanced Display"},
        {6.5f, "mtxe_create_menu_effects", nullptr}, {8.0f, nullptr, "Effects"},
        {8.5f, "mtxe_create_menu_triggers", nullptr}, {10.0f, nullptr, "Trigger Calibration, LT 0.3 RT 0.7"},
        {15.0f, "mtxe_create_menu_alerts", nullptr}, {16.5f, nullptr, "Alerts"},
        {17.0f, "mtxe_create_menu_lighting", nullptr}, {18.5f, nullptr, "Lighting"},
    };
    constexpr int n = sizeof kSteps / sizeof *kSteps;
    if (step < n && t >= kSteps[step].at) {
        const S& s = kSteps[step++];
        if (step == 1) TestPhotoFolder();
        if (s.script) { Log("menu test: %s", s.script); EngineRunScript(s.script); }
        if (s.shot) { DumpMenu(s.shot); g_test.shot = s.shot; }
        if (step == 9) { g_test.holdLt = 0.3f; g_test.holdRt = 0.7f; }
    }
    // the mouse on that page: point at an item, change an option on both sides, wheel, right click
    static const struct { float at; float u, v; int l, r; const char* what; } kMouse[] = {
        {10.5f, 0, 0, 0, 0, "second item"}, {11.5f, 0, 0, 2, 0, "left side of its option box: click"},
        {12.5f, 0, 0, 1, 0, "right side of its option box: click"}, {13.5f, 0, 0, 0, 1, "right click"},
    };
    static int ms = 0;
    if (ms < 4 && t >= kMouse[ms].at) {
        const auto& m = kMouse[ms++];
        g_testMouse = true;
        uint8_t* menu = Find(Crc("current_menu"));
        uint8_t* item = menu ? Child(menu) : nullptr;
        if (item && Next(item)) item = Next(item);
        if (item) {
            Box b = Own(Child(item)), o;   // its label
            for (uint8_t* g = Child(item); g; g = Next(g))
                if (m.l && OptionBox(g, o)) b = o;
            const float x = m.l == 1 ? b.x1 - 20 : m.l == 2 ? b.x0 + 20 : (b.x0 + b.x1) * 0.5f, y = (b.y0 + b.y1) * 0.5f;
            float sx = 1;
            if (g_cfg.uiKeep43) sx = (4.0f / 3.0f) / (16.0f / 9.0f);
            g_testU = 0.5f + (x - 320) / 640 * sx;
            g_testV = y / kMenuH;
            Log("menu test: mouse at %.0f %.0f (item box %.0f..%.0f x %.0f..%.0f): %s", x, y, b.x0, b.x1, b.y0, b.y1, m.what);
        }
        if (m.l) ++g_testL;
        if (m.r) ++g_testR;
    }
    static int shots = 0;
    static const char* const kAfter[] = {"mouse: second item selected", "mouse: value down", "mouse: value up again", "mouse: went back"};
    if (shots < 4 && t >= kMouse[shots].at + 0.8f) { DumpMenu(kAfter[shots]); g_test.shot = kAfter[shots++]; }
}

// mouse=N: N s in, the mouse on whatever menu is open (the main menu; with ride=R the pause menu, Start pressed 2 s
// before): point at the third item, click it, then a right click in the menu that opened.
void TestMouseStep() {
    static DWORD t0 = GetTickCount();
    static int step = 0;
    const float t = (GetTickCount() - t0) / 1000.0f - g_test.mouseAt;
    if (step == 0 && t >= -2) {
        step = 1;
        TestPhotoFolder();
        g_test.holdRt = 0;
        if (g_test.rideAt) g_test.startUntil = GetTickCount() + 150;
    }
    auto shot = [](const char* what) { DumpMenu(what); g_test.shot = what; };
    if (step == 1 && t >= 0) {
        step = 2;
        uint8_t* menu = Find(Crc("current_menu"));
        uint8_t* item = menu ? Child(menu) : nullptr;
        for (int i = 0; i < 2 && item && Next(item); ++i) item = Next(item);
        if (item) {
            const Box b = Whole(item);
            const float sx = g_cfg.uiKeep43 ? 0.75f : 1.0f;   // a 16:9 picture
            g_testMouse = true;
            g_testU = 0.5f + ((b.x0 + b.x1) * 0.5f - 320) / 640 * sx;
            g_testV = (b.y0 + b.y1) * 0.5f / kMenuH;
            Log("mouse test: at item %08X, box %.0f..%.0f x %.0f..%.0f", Id(item), b.x0, b.x1, b.y0, b.y1);
        } else Log("mouse test: no open menu");
    }
    if (step == 2 && t >= 1) { step = 3; shot("mouse on the third item"); }
    if (step == 3 && t >= 1.5f) { step = 4; ++g_testL; }
    if (step == 4 && t >= 4) { step = 5; shot("after the click"); }
    if (step == 5 && t >= 4.5f) { step = 6; ++g_testR; }
    if (step == 6 && t >= 7) { step = 7; shot("after the right click"); }
}

// mouse=N,riders: Select Rider opened N s in; point at two riders, choose the second; the same on Select Bike; then the
// Select Level screen.
void TestRidersStep() {
    static DWORD t0 = GetTickCount();
    static int step = 0;
    const float t = (GetTickCount() - t0) / 1000.0f - g_test.mouseAt;
    // item: 100 + n clicks a part of Select Level, 200 presses right as a controller does (to compare)
    static const char* const kParts[] = {"select_circuit_menu_arrow_r", "select_level_name", "select_level_menu_arrow_r", "select_circuit_text"};
    static const struct { float at; int item; bool click; const char* shot; } kSteps[] = {
        {0, -1, false, nullptr}, {4, -1, false, "Select Rider"},
        {4.5f, 3, false, nullptr}, {7, -1, false, "mouse on the 4th rider"},
        {7.1f, 2, false, nullptr}, {7.5f, 200, false, nullptr}, {9.8f, -1, false, "controller to the 4th rider"},
        {9.9f, 8, false, nullptr},
        {10.5f, -1, true, nullptr}, {14, -1, false, "clicked: Select Bike"},
        {14.5f, 1, false, nullptr}, {17, -1, false, "mouse on the 2nd bike"},
        {17.5f, 0, false, nullptr}, {20, -1, false, "mouse on the 1st bike"},
        {20.5f, -1, true, nullptr}, {24.5f, -1, false, "clicked: Select Level"},
        {25, 100, true, nullptr}, {26.5f, -1, false, "clicked the category's right arrow"},
        {27, 101, true, nullptr}, {28.5f, -1, false, "clicked the track's name"},
        {29, 102, true, nullptr}, {30.5f, -1, false, "clicked the track's right arrow"},
        {31, 103, true, nullptr}, {32.5f, -1, false, "clicked the category's name"},
    };
    if (step >= (int)(sizeof kSteps / sizeof *kSteps) || t < kSteps[step].at) return;
    const auto& s = kSteps[step++];
    if (step == 1) { TestPhotoFolder(); EngineRunScript("mtxe_test_riders"); }
    if (s.item == 200) Press(2);
    else if (s.item >= 0) {
        uint8_t* menu = Find(Crc("current_menu"));
        uint8_t* item = menu ? Child(menu) : nullptr;
        if (s.item >= 100) item = Find(Crc(kParts[s.item - 100]));
        for (int i = 0; s.item < 100 && i < s.item && item && Next(item); ++i) item = Next(item);
        if (item) {
            const Box b = Whole(item);
            g_testMouse = true;
            g_testU = 0.5f + ((b.x0 + b.x1) * 0.5f - 320) / 640 * (g_cfg.uiKeep43 ? 0.75f : 1.0f);
            g_testV = (b.y0 + b.y1) * 0.5f / kMenuH;
            Log("mouse test: at item %d %08X, box %.0f..%.0f x %.0f..%.0f", s.item, Id(item), b.x0, b.x1, b.y0, b.y1);
        } else Log("mouse test: no open menu");
    }
    if (s.click) ++g_testL;
    if (s.shot) { DumpMenu(s.shot); g_test.shot = s.shot; }
}

// mouse=N,cheats: the cheat code screen opened N s in; keys pointed at and clicked, Backspace, then Try Code.
void TestCheatsStep() {
    static DWORD t0 = GetTickCount();
    static int step = 0;
    const float t = (GetTickCount() - t0) / 1000.0f - g_test.mouseAt;
    static const struct { float at; int row, key; bool click; const char* shot; } kSteps[] = {
        {0, -1, 0, false, nullptr}, {4, -1, 0, false, "cheat code screen"},
        {4.2f, 0, 2, false, nullptr}, {4.9f, -1, 0, false, "mouse on row 1 key 3"},
        {5, 2, 1, true, nullptr}, {5.7f, 3, 4, true, nullptr}, {6.4f, 0, 0, true, nullptr}, {7.3f, -1, 0, false, "typed row 3 key 2, row 4 key 5, row 1 key 1"},
        {7.5f, 4, 1, true, nullptr}, {8.4f, -1, 0, false, "clicked Backspace"},
        {8.6f, 5, 0, false, nullptr}, {9.2f, -1, 0, false, "mouse on Try Code"},
        {9.3f, 5, 0, true, nullptr}, {12, -1, 0, false, "clicked Try Code"},
    };
    if (step >= (int)(sizeof kSteps / sizeof *kSteps) || t < kSteps[step].at) return;
    const auto& s = kSteps[step++];
    if (step == 1) { TestPhotoFolder(); EngineRunScript("mtxe_test_cheats"); }
    if (s.row >= 0) {
        uint8_t* menu = Find(Crc("current_menu"));
        uint8_t* e = menu ? Child(menu) : nullptr;
        for (int i = 0; i < s.row && e; ++i) e = Next(e);
        if (e) e = Child(e);
        for (int i = 0; i < s.key && e; ++i) e = Next(e);
        if (e) {
            const Box b = Whole(e);
            g_testMouse = true;
            g_testU = 0.5f + ((b.x0 + b.x1) * 0.5f - 320) / 640 * (g_cfg.uiKeep43 ? 0.75f : 1.0f);
            g_testV = (b.y0 + b.y1) * 0.5f / kMenuH;
            Log("mouse test: at row %d key %d (%08X), box %.0f..%.0f x %.0f..%.0f", s.row, s.key, Id(e), b.x0, b.x1, b.y0, b.y1);
        } else Log("mouse test: no such key");
    }
    if (s.click) ++g_testL;
    if (s.shot) g_test.shot = s.shot;
}

// mouse=N,mapper: the controller mapper warning on the open menu; the mouse on its second button, OK clicked, then the menu
// under it; shown again, and with the d-pad: down, up, down, A (Don't Show Again).
void TestMapperStep() {
    static DWORD t0 = GetTickCount();
    static int step = 0;
    const float t = (GetTickCount() - t0) / 1000.0f - g_test.mouseAt;
    static const struct { float at; int item; bool click, show; const char* shot; uint32_t press; } kSteps[] = {
        {0, -1, false, true, nullptr}, {3, -1, false, false, "mapper warning"},
        {3.2f, 1, false, false, nullptr}, {4, -1, false, false, "mouse on the second button"},
        {4.2f, 0, true, false, nullptr}, {6, -1, false, false, "OK clicked: the menu again"},
        {6.2f, 2, false, false, nullptr}, {7, -1, false, false, "mouse on the menu's third item"},
        {7.2f, -1, false, true, nullptr}, {10.5f, -1, false, false, "shown again"},
        {11, -1, false, false, nullptr, 4}, {11.7f, -1, false, false, "d-pad down"}, {12, -1, false, false, nullptr, 1}, {12.7f, -1, false, false, "d-pad up"},
        {13, -1, false, false, nullptr, 4}, {13.5f, -1, false, false, nullptr, 32}, {15, -1, false, false, "A on Don't Show Again"},
        // then the Alerts page: Controller Apps must be off there, and stay so when Controller Lost is changed and saved
        {15.5f, -2, false, false, nullptr}, {17.5f, -1, false, false, "Alerts page"}, {17.7f, -1, false, false, nullptr, 8},
        {18.5f, -1, false, false, "Controller Lost off"}, {18.7f, -1, false, false, nullptr, 16},
    };
    static bool started = false;   // with ride=N: over the pause menu, and Start instead of A
    if (g_test.rideAt > 0 && !started && t >= -3) { started = true; g_test.startUntil = GetTickCount() + 150; Log("mouse test: Start (pause)"); }
    if (step >= (int)(sizeof kSteps / sizeof *kSteps) || t < kSteps[step].at) return;
    const auto& s = kSteps[step++];
    if (step == 1) TestPhotoFolder();
    if (s.shot) Log("mouse test: %s: game paused %d", s.shot, (int)EngineGamePaused());
    if (s.press == 32 && g_test.rideAt > 0) { g_test.startUntil = GetTickCount() + 150; return; }
    if (s.show) MapperTestShow();
    if (s.item == -2) EngineRunScript("mtxe_create_menu_alerts");
    if (s.item >= 0) {
        uint8_t* menu = Find(Crc(MapperOpen() ? "mtxe_mapper_vmenu" : "current_menu"));
        uint8_t* e = menu ? Child(menu) : nullptr;
        for (int i = 0; i < s.item && e; ++i) e = Next(e);
        if (e) {
            const Box b = Whole(e);
            g_testMouse = true;
            g_testU = 0.5f + ((b.x0 + b.x1) * 0.5f - 320) / 640 * (g_cfg.uiKeep43 ? 0.75f : 1.0f);
            g_testV = (b.y0 + b.y1) * 0.5f / kMenuH;
            Log("mouse test: at item %d of %s (%08X), box %.0f..%.0f x %.0f..%.0f", s.item, MapperOpen() ? "the warning" : "the menu", Id(e), b.x0, b.x1, b.y0, b.y1);
        } else Log("mouse test: no such item");
    }
    if (s.click) ++g_testL;
    if (s.press) Press(s.press);
    if (s.shot) g_test.shot = s.shot;
}

// ---- the pointer --------------------------------------------------------------------------------------------
bool g_visible = false, g_inMenu = false;
float g_u = 0, g_v = 0;                 // the pointer in the picture, 0..1
uint32_t g_target = 0, g_selected = 0;  // item to select (for the script); item the mouse selected last
uint32_t g_targetRow = 0;               // ...and the row it is in, on the on-screen keyboard
uint32_t g_refused = 0;                 // a greyed out item under the pointer
bool g_focused = false;                 // the script selected g_target
const void* g_menu = nullptr;           // the open menu, to notice a new one (never read through)
DWORD g_menuSince = 0;
std::deque<uint32_t> g_presses;         // buttons to press, one after the other
int g_pressFrame = 0;
uint32_t g_now = 0;

float Aspect() {
    unsigned w = 0, h = 0;
    DisplayPictureSize(w, h);
    return h ? (float)w / h : 4.0f / 3.0f;
}

void Press(uint32_t m) { if (g_presses.size() < 4) g_presses.push_back(m); }

void StepPresses() {   // 3 frames down, 3 up: the menus act on the press
    g_now = 0;
    if (g_presses.empty()) { g_pressFrame = 0; return; }
    if (g_pressFrame < 3) g_now = g_presses.front();
    if (++g_pressFrame >= 6) { g_pressFrame = 0; g_presses.pop_front(); }
}

struct Hit { uint32_t id = 0, row = 0; bool option = false; int side = 0; };   // side: on its option box, -1 the left half, 1 the right
// The on-screen keyboard (cheat codes, names; user 2026-12-26: "the cheats dont navigate properly with mouse") is a menu of
// rows, each a menu of keys.
bool Grid(const uint8_t* menu) { static const uint32_t k = Crc("keyboard_vmenu"); return Id(menu) == k; }
Hit HitTest(uint8_t* menu, float x, float y) {
    Hit h;
    uint8_t* item = nullptr;
    if (Grid(menu)) {
        int rows = 0;
        for (uint8_t* r = Child(menu); r && rows < 16; r = Next(r), ++rows) {
            int keys = 0;
            for (uint8_t* c = Child(r); c && keys < 32; c = Next(c), ++keys)
                if (Whole(c).has(x, y)) { h.id = Id(c); h.row = Id(r); return h; }
        }
        return h;
    }
    float best = 1e9f;
    int n = 0;
    for (uint8_t* c = Child(menu); c && n < 64; c = Next(c), ++n) {   // rows overlap a little (icons): the nearest one
        Box b = Whole(c);
        if (!b.ok()) continue;
        b.x0 -= 4; b.x1 += 4;
        if (!b.has(x, y)) continue;
        // (across: for the menus in a row, riders, bikes, circuits)
        const float d = std::fabs(y - (b.y0 + b.y1) * 0.5f) + std::fabs(x - (b.x0 + b.x1) * 0.5f) * 0.01f;
        if (d < best) { best = d; item = c; }
    }
    if (!item) return h;
    h.id = Id(item);
    int k = 0;
    for (uint8_t* g = Child(item); g && k < 16; g = Next(g), ++k)
        if (Box o; OptionBox(g, o)) {
            h.option = true;
            if (o.has(x, y)) h.side = x < (o.x0 + o.x1) * 0.5f ? -1 : 1;
        }
    return h;
}

// Select Level and the career's Select Series show one category and one track, each between two arrows, no items: what a
// click there presses. (The arrows of the line that isn't selected have no size.)
uint32_t LevelClick(float x, float y) {
    auto box = [](const char* id) { const uint8_t* e = Find(Crc(id)); return e ? Whole(e) : Box{}; };
    auto on = [&](Box b, float pad) { b.x0 -= pad; b.x1 += pad; b.y0 -= pad; b.y1 += pad; return b.x1 - b.x0 > 2 * pad + 4 && b.has(x, y); };
    for (const char* id : {"select_circuit_menu_arrow_l", "select_level_menu_arrow_l", "level_menu_arrow_l"}) if (on(box(id), 8)) return 8;
    for (const char* id : {"select_circuit_menu_arrow_r", "select_level_menu_arrow_r", "level_menu_arrow_r"}) if (on(box(id), 8)) return 2;
    const bool track = box("select_level_menu_arrow_r").ok() || box("select_level_menu_arrow_l").ok();   // choosing the track
    if (on(box("select_level_name"), 4)) return 32;
    if (on(box("select_circuit_text"), 4)) return track ? 16 : 32;
    return 0;
}
// The menu's items are side by side (Select Rider, Select Bike): left / right go through them.
bool InARow(const uint8_t* menu) {
    Box a;
    int n = 0;
    for (const uint8_t* c = Child(menu); c && n < 64; c = Next(c), ++n) {
        const Box b = Whole(c);
        if (!b.ok()) continue;
        if (a.ok()) return std::fabs(b.x0 - a.x0) > std::fabs(b.y0 - a.y0);
        a = b;
    }
    return false;
}

}  // namespace

// ---- the pointer's picture ---------------------------------------------------------------------------------
// user 2026-12-28: "is there any way we can change the in game cursor with the one on the game?" The game has a yellow arrow of its own, left over from
// its makers' tools (scripts\\debugger\\mouse.qb). Read from the player's data folder: 16 or 256 colours (BGRA), Morton order, bottom row first.
namespace {
struct Picture { int w = 0, h = 0; std::vector<uint32_t> px; };   // 0xAARRGGBB
const Picture& GameArrow() {
    static Picture a;
    static bool read = false;
    if (read) return a;
    read = true;
    std::vector<uint8_t> b(8192);
    FILE* f = nullptr;
    const std::string path = g_cfg.gameDir + "\\data\\images\\PanelSprites\\SkateSprites\\mouse_cursorZimg";
    if (fopen_s(&f, path.c_str(), "rb") || !f) { Log("mouse: the game's pointer isn't there, the usual arrow"); return a; }
    b.resize(fread(b.data(), 1, b.size(), f));
    fclose(f);
    auto u32 = [&](size_t at) { uint32_t v; memcpy(&v, &b[at], 4); return v; };
    const bool head = b.size() > 32;
    const uint32_t w = head ? u32(8) : 0, h = head ? u32(12) : 0, pal = head ? u32(28) : 0, uw = head ? u32(24) & 0xFFFF : 0, uh = head ? u32(24) >> 16 : 0;
    auto pow2 = [](uint32_t v) { return v >= 4 && v <= 64 && !(v & (v - 1)); };
    if (!pow2(w) || !pow2(h) || (pal != 64 && pal != 1024) || !uw || !uh || uw > w || uh > h || b.size() < 32 + pal + w * h) {
        Log("mouse: the game's pointer can't be read (%u bytes), the usual arrow", (unsigned)b.size());
        return a;
    }
    std::vector<uint32_t> all(uw * uh);
    uint32_t x0 = uw, y0 = uh, x1 = 0, y1 = 0;
    for (uint32_t y = 0; y < uh; ++y)
        for (uint32_t x = 0; x < uw; ++x) {
            const uint32_t sy = h - 1 - y;
            uint32_t at = 0, bit = 0;
            for (uint32_t m = 1; m < w || m < h; m <<= 1) {
                if (m < w) { if (x & m) at |= 1u << bit; ++bit; }
                if (m < h) { if (sy & m) at |= 1u << bit; ++bit; }
            }
            const uint32_t c = u32(32 + (b[32 + pal + at] % (pal / 4)) * 4);
            all[y * uw + x] = c;
            if (c >> 24) { x0 = std::min(x0, x); y0 = std::min(y0, y); x1 = std::max(x1, x + 1); y1 = std::max(y1, y + 1); }
        }
    if (x1 <= x0 || y1 <= y0) return a;
    a.w = (int)(x1 - x0); a.h = (int)(y1 - y0);
    for (uint32_t y = y0; y < y1; ++y) a.px.insert(a.px.end(), &all[y * uw + x0], &all[y * uw + x0] + a.w);
    Log("mouse: the game's own pointer (%d x %d)", a.w, a.h);
    return a;
}
// The shadow the game's menu text has (user 2026-12-28: "style the cursor to have subshadow like the mtx graphics"): the same shape in black at 42 %
// (measured in a picture of the menu), down and to the right. The picture grows by that much; the tip stays where it is.
void AddShadow(Picture& a) {
    const int by = std::max(2, (int)std::lround(a.h * 0.13f));
    Picture o;
    o.w = a.w + by; o.h = a.h + by;
    o.px.resize((size_t)o.w * o.h);
    auto at = [&](int x, int y) { return x < 0 || y < 0 || x >= a.w || y >= a.h ? 0u : a.px[(size_t)y * a.w + x]; };
    for (int y = 0; y < o.h; ++y)
        for (int x = 0; x < o.w; ++x) {
            const uint32_t c = at(x, y);
            const float top = (c >> 24) / 255.0f, under = (at(x - by, y - by) >> 24) / 255.0f * 0.42f * (1 - top), all = top + under;
            uint32_t p = (uint32_t)std::lround(all * 255);
            for (int n = 16; n >= 0; n -= 8) p = p << 8 | (all > 0 ? (uint32_t)std::lround((c >> n & 255) * top / all) : 0);
            o.px[(size_t)y * o.w + x] = p;
        }
    a = std::move(o);
}
// The arrow h rows high (its shadow comes on top of that), smooth. Colours are weighted by how solid they are, or the edge picks up the see-through white.
const Picture& Arrow(int h) {
    static std::map<int, Picture> made;
    Picture& out = made[h];
    const Picture& a = GameArrow();
    if (!out.px.empty() || a.px.empty()) return out;
    const float k = (float)h / a.h;
    out.h = h;
    out.w = std::max(1, (int)std::lround(a.w * k));
    out.px.resize((size_t)out.w * out.h);
    auto cubic = [](float t) { t = std::fabs(t); return t < 1 ? (1.5f * t - 2.5f) * t * t + 1 : t < 2 ? ((-0.5f * t + 2.5f) * t - 4) * t + 2 : 0.0f; };
    for (int y = 0; y < out.h; ++y)
        for (int x = 0; x < out.w; ++x) {
            const float sx = (x + 0.5f) / k - 0.5f, sy = (y + 0.5f) / k - 0.5f;
            const int ix = (int)std::floor(sx), iy = (int)std::floor(sy);
            float s[4] = {};
            for (int j = iy - 1; j <= iy + 2; ++j)
                for (int i = ix - 1; i <= ix + 2; ++i) {
                    if (i < 0 || j < 0 || i >= a.w || j >= a.h) continue;
                    const uint32_t c = a.px[(size_t)j * a.w + i];
                    const float q = cubic(sx - i) * cubic(sy - j) * (c >> 24) / 255.0f;
                    s[0] += q; s[1] += q * (c >> 16 & 255); s[2] += q * (c >> 8 & 255); s[3] += q * (c & 255);
                }
            uint32_t c = 0;
            if (s[0] > 0.01f) {
                c = (uint32_t)std::lround(std::clamp(s[0], 0.0f, 1.0f) * 255);
                for (int n = 1; n < 4; ++n) c = c << 8 | (uint32_t)std::lround(std::clamp(s[n] / s[0], 0.0f, 255.0f));
            }
            out.px[(size_t)y * out.w + x] = c;
        }
    AddShadow(out);
    return out;
}
int ArrowHeight(int picture) { return std::clamp((int)std::lround(picture * 0.037f), 20, 96); }   // 40 at 1080
}  // namespace

HCURSOR MousePointer() {
    static std::map<int, HCURSOR> made;
    static HCURSOR plain = LoadCursor(nullptr, IDC_ARROW);
    RECT c{};
    HWND wnd = DisplayWindow();
    if (!wnd || !GetClientRect(wnd, &c) || c.bottom <= 0) return plain;
    const int h = ArrowHeight(c.bottom);
    if (const auto it = made.find(h); it != made.end()) return it->second;
    HCURSOR& cur = made[h];
    cur = plain;
    const Picture& a = Arrow(h);
    if (a.px.empty()) return cur;
    BITMAPV5HEADER v{};
    v.bV5Size = sizeof v; v.bV5Width = a.w; v.bV5Height = -a.h; v.bV5Planes = 1; v.bV5BitCount = 32; v.bV5Compression = BI_BITFIELDS;
    v.bV5RedMask = 0xFF0000; v.bV5GreenMask = 0xFF00; v.bV5BlueMask = 0xFF; v.bV5AlphaMask = 0xFF000000;
    void* bits = nullptr;
    HDC dc = GetDC(nullptr);
    HBITMAP colour = CreateDIBSection(dc, (BITMAPINFO*)&v, DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, dc);
    const std::vector<uint8_t> none((size_t)((a.w + 15) / 16 * 2) * a.h, 0);
    HBITMAP mask = CreateBitmap(a.w, a.h, 1, 1, none.data());
    if (colour && bits && mask) {
        memcpy(bits, a.px.data(), a.px.size() * 4);
        ICONINFO ii{FALSE, (DWORD)(h / 16), (DWORD)(h / 16), mask, colour};   // the tip is one of its 16 rows in
        if (HCURSOR made1 = CreateIconIndirect(&ii)) cur = made1;
    }
    if (colour) DeleteObject(colour);
    if (mask) DeleteObject(mask);
    Log("mouse: pointer %d x %d for a picture %ld high%s", a.w, a.h, c.bottom, cur == plain ? ": not made, the usual arrow" : "");
    return cur;
}

bool MouseInMenu() { return g_inMenu && g_visible; }
uint32_t MouseMenuPad() { return g_now; }

bool __cdecl MTXE_MouseTarget(void* /*params*/, void* script) {
    using AddChecksum_t = void(__fastcall*)(void* cstruct, void* edx, uint32_t name, uint32_t value);
    static const uint32_t kItem = Crc("item"), kRow = Crc("row");
    void* out = script ? *(void**)((uint8_t*)script + 0x14) : nullptr;
    if (!out || !g_target) return false;
    ((AddChecksum_t)0x412390)(out, nullptr, kItem, g_target);
    if (g_targetRow) ((AddChecksum_t)0x412390)(out, nullptr, kRow, g_targetRow);
    return true;
}

bool __cdecl MTXE_MouseFocused(void* /*params*/, void* /*script*/) { g_focused = true; return true; }

void MousePoll() {
    if (*g_test.script) TestDoStep();
    if (g_test.menuAt > 0) TestMenuStep();
    if (g_test.mouseAt > 0) g_test.mapper ? TestMapperStep() : g_test.cheats ? TestCheatsStep() : g_test.riders ? TestRidersStep() : TestMouseStep();
    static POINT last{};
    static unsigned lWas = 0, rWas = 0;
    int dx = 0, dy = 0, wheel = 0;
    POINT p{};
    unsigned l = 0, r = 0;
    const bool photo = PhotoActive() || PhotoBlocksInput();
    bool valid;
    if (g_testMouse) {
        valid = true;
        p = {(LONG)(g_testU * 10000), (LONG)(g_testV * 10000)};
        l = g_testL; r = g_testR;
    } else {
        valid = KeysFront() && KeysMouse(p, l, r);
        if (!photo) KeysTakeMouse(dx, dy, wheel);   // photo mode takes its own
    }
    const bool lClick = l != lWas, rClick = r != rWas;
    lWas = l; rWas = r;
    uint8_t* menu = nullptr;
    if (valid && !photo && (EngineGamePaused() || GameInFrontEnd() || GameInPaddock())) menu = Find(Crc(MapperOpen() ? "mtxe_mapper_vmenu" : "current_menu"));
    g_inMenu = menu != nullptr;
    if (!menu) { g_visible = false; g_menu = nullptr; g_presses.clear(); g_now = 0; last = p; return; }
    if (menu != g_menu) { g_menu = menu; g_menuSince = GetTickCount(); g_selected = g_refused = 0; g_presses.clear(); }

    // the controller or the arrow keys in use: the pointer goes until the mouse moves again
    const PadState s = PadsGet(0);
    if (!g_testMouse && ((s.connected && (s.buttons || std::fabs(s.lx) > 0.5f || std::fabs(s.ly) > 0.5f)) || KeyDown(VK_UP) || KeyDown(VK_DOWN) ||
        KeyDown(VK_LEFT) || KeyDown(VK_RIGHT))) { g_visible = false; g_selected = 0; last = p; }
    const bool moved = std::abs(p.x - last.x) + std::abs(p.y - last.y) > (g_visible ? 0 : 3);
    if (moved) { last = p; g_visible = true; }
    if (lClick || rClick) g_visible = true;
    if (g_testMouse) { g_u = g_testU; g_v = g_testV; }
    else if (!DisplayToPicture(p, g_u, g_v)) { StepPresses(); return; }

    float x = g_u * 640.0f;
    const float a = Aspect();
    if (g_cfg.uiKeep43 && a > 4.0f / 3.0f + 0.01f) x = 320.0f + (g_u - 0.5f) * 640.0f * a / (4.0f / 3.0f);
    const float y = g_v * kMenuH;
    // a new menu slides in first and then selects its remembered item
    static bool pending = false;
    pending |= moved;
    if ((pending || lClick) && g_presses.empty() && GetTickCount() - g_menuSince > 500) {
        pending = false;
        const Hit h = HitTest(menu, x, y);
        if (h.id != g_refused) g_refused = 0;
        if (h.id && h.id != g_selected && !g_refused) {
            g_target = h.id;
            g_targetRow = h.row;
            g_focused = false;
            EngineRunScript("mtxe_mouse_focus");
            (g_focused ? g_selected : g_refused) = h.id;
            g_target = g_targetRow = 0;
        }
        // an option's label only selects it: the game's own action there is a jump to Done
        if (lClick && h.id && !g_refused && (h.side || !h.option)) Press(h.side < 0 ? 8 : h.side > 0 ? 2 : 32);
    }
    if (lClick && !g_refused && g_presses.empty() && GetTickCount() - g_menuSince > 500)
        if (const uint32_t m = LevelClick(x, y)) Press(m);
    if (rClick) Press(16);
    static int turned = 0;
    turned += wheel;
    const bool row = std::abs(turned) >= WHEEL_DELTA && InARow(menu);
    for (; turned >= WHEEL_DELTA; turned -= WHEEL_DELTA) { Press(row ? 8 : 1); g_selected = 0; }
    for (; turned <= -WHEEL_DELTA; turned += WHEEL_DELTA) { Press(row ? 2 : 4); g_selected = 0; }
    StepPresses();
}

void MouseDraw(IDirect3DDevice9* dev) {
    if (!dev || !MouseInMenu() || !(DisplayExclusive() || g_testMouse)) return;
    IDirect3DSurface9* rt = nullptr;
    if (FAILED(dev->GetRenderTarget(0, &rt)) || !rt) return;
    D3DSURFACE_DESC d{};
    rt->GetDesc(&d);
    rt->Release();
    IDirect3DStateBlock9* sb = nullptr;   // for this frame only: state blocks must not outlive a device reset
    if (FAILED(dev->CreateStateBlock(D3DSBT_ALL, &sb)) || !sb) return;
    const D3DVIEWPORT9 vp{0, 0, d.Width, d.Height, 0.0f, 1.0f};
    dev->SetViewport(&vp);
    dev->SetPixelShader(nullptr);
    dev->SetVertexShader(nullptr);
    dev->SetTexture(0, nullptr);
    dev->SetFVF(D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
    for (auto [st, v] : {std::pair{D3DRS_ZENABLE, 0ul}, {D3DRS_ZWRITEENABLE, 0ul}, {D3DRS_ALPHATESTENABLE, 0ul}, {D3DRS_FOGENABLE, 0ul},
                         {D3DRS_LIGHTING, 0ul}, {D3DRS_STENCILENABLE, 0ul}, {D3DRS_SCISSORTESTENABLE, 0ul}, {D3DRS_ALPHABLENDENABLE, 0ul},
                         {D3DRS_CULLMODE, (DWORD)D3DCULL_NONE}, {D3DRS_COLORWRITEENABLE, 0x7ul}})
        dev->SetRenderState(st, v);
    dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    dev->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
    dev->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    const float px = std::floor(g_u * d.Width) - 0.5f, py = std::floor(g_v * d.Height) - 0.5f;
    struct V { float x, y, z, rhw; D3DCOLOR c; };
    const int high = ArrowHeight((int)d.Height);
    if (const Picture& a = Arrow(high); !a.px.empty()) {   // the game's: a small square for each of its points, so nothing has to outlive a reset
        static std::vector<V> q;
        q.clear();
        const float ox = px - high / 16, oy = py - high / 16;
        for (int y = 0; y < a.h; ++y)
            for (int x = 0; x < a.w; ++x) {
                const uint32_t c = a.px[(size_t)y * a.w + x];
                if (!(c >> 24)) continue;
                const float l = ox + x, t = oy + y;
                for (const auto [i, j] : {std::pair{0, 0}, {1, 0}, {0, 1}, {1, 0}, {1, 1}, {0, 1}}) q.push_back({l + i, t + j, 0, 1, c});
            }
        dev->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
        dev->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_DIFFUSE);
        dev->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
        dev->SetRenderState(D3DRS_SEPARATEALPHABLENDENABLE, FALSE);
        dev->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
        dev->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
        dev->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
        dev->DrawPrimitiveUP(D3DPT_TRIANGLELIST, (UINT)(q.size() / 3), q.data(), sizeof(V));
        if (static bool told = false; g_testMouse && !told) { told = true; MousePointer(); }
        sb->Apply();
        sb->Release();
        return;
    }
    // the usual arrow: outline, then the inside a little smaller; triangles over its 7 corners
    static const float kArrow[7][2] = {{0, 0}, {0, 17}, {4, 13.2f}, {6.6f, 19}, {9.4f, 17.8f}, {6.9f, 12}, {12, 12}};
    static const float kInside[7][2] = {{1.2f, 2.9f}, {1.2f, 14.2f}, {4.4f, 11.2f}, {7.2f, 17.3f}, {7.8f, 17}, {5.1f, 10.8f}, {9.1f, 10.8f}};
    static const int kTri[5][3] = {{0, 1, 2}, {0, 2, 5}, {0, 5, 6}, {2, 3, 4}, {2, 4, 5}};
    const float k = std::max(1.0f, d.Height / 720.0f);
    V v[30];
    int n = 0;
    for (const auto* shape : {kArrow, kInside})
        for (const auto& t : kTri)
            for (int i : t) v[n++] = {px + shape[i][0] * k, py + shape[i][1] * k, 0, 1, shape == kArrow ? 0xFF000000 : 0xFFFFFFFF};
    dev->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 10, v, sizeof(V));
    sb->Apply();
    sb->Release();
}
