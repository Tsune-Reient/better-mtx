// Warning when a controller mapper is at work (1.6; user 2026-12-26: "an alert where it says that controller functions may be
// impacted when it detects any controller mapper/driver running"). What counts as one: mapper_scan.cpp.
//  * Looked for on a thread of its own (every 10 s, lowest priority) while a controller is connected; with none, whether one
//    is there that another program holds: that gets a text of its own, and SDL looks again once it is let go.
//  * Shown in the menus (main menu, paddock, pause), never over a ride: the game's own warning box
//    (mtxe_mapper_warning, tools\menu_settings.py), once per start, with OK and Don't Show Again (MapperWarning=0).
#include "mapper.h"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>

#include "config.h"
#include "discord.h"
#include "log.h"
#include "net_riders.h"
#include "mapper_scan.h"
#include "pads.h"
#include "patches.h"
#include "photo_engine.h"
#include "photo_mode.h"
#include "settings_menu.h"
#include "test.h"

namespace {
uint32_t Crc(const char* s) {
    uint32_t c = 0xFFFFFFFFu;
    for (; *s; ++s) {
        c ^= (uint8_t)(*s >= 'A' && *s <= 'Z' ? *s + 32 : *s);
        for (int k = 0; k < 8; ++k) c = c & 1 ? (c >> 1) ^ 0xEDB88320u : c >> 1;
    }
    return c;
}
const void* Element(const char* id) {   // a screen element by its id (as mouse.cpp)
    void* reg = *(void**)0x66F688;
    return reg ? ((void*(__fastcall*)(void*, void*, uint32_t))0x4209C0)(reg, nullptr, Crc(id)) : nullptr;
}
const auto GlobalInt = (int(__cdecl*)(uint32_t, int))0x413740;

std::mutex g_mutex;
std::string g_text;                 // guarded
std::atomic<bool> g_found{false};   // g_text is set, not shown yet
bool g_shown = false, g_open = false;

DWORD WINAPI Watch(LPVOID) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
    std::string idleWas;
    bool held = false, told = false;
    for (Sleep(3000);; Sleep(held ? 2000 : 10000)) {
        const bool none = PadsConnectedCount() <= 0, was = held;
        held = none && MapperPadHeld();
        if (held && !was) { Sleep(1500); held = MapperPadHeld(); }   // not just someone looking at it
        if (was && !held && none) { Log("controller let go by the other program: looking again"); PadsLookAgain(); }
        if (told || !g_cfg.mapperWarning || (none && !held)) continue;
        std::vector<std::string> idle;
        auto names = MapperScan(PadsMapperSigns(), &idle);
        if (held) {
            names.insert(names.end(), idle.begin(), idle.end());
            Log("a controller is connected, but %s holds it: no input", names.empty() ? "another program" : names[0].c_str());
            { std::lock_guard lock(g_mutex); g_text = MapperHeldMessage(names); }
            g_found = told = true;
            continue;
        }
        std::string i;
        for (const auto& s : idle) i += (i.empty() ? "" : ", ") + s;
        if (i != idleWas && !i.empty()) Log("controller mappers: %s open, but no virtual controller: left alone", i.c_str());
        idleWas = i;
        if (names.empty()) continue;
        std::string all;
        for (const auto& s : names) all += (all.empty() ? "" : ", ") + s;
        Log("controller mappers at work: %s", all.c_str());
        { std::lock_guard lock(g_mutex); g_text = MapperMessage(names); }
        g_found = told = true;   // once per start
    }
}
}  // namespace

void MapperPoll() {
    static bool started = false;
    if (!started) {
        started = true;
        if (!g_test.on) if (HANDLE t = CreateThread(nullptr, 0, Watch, nullptr, 0, nullptr)) CloseHandle(t);
    }
    if (g_open && !Element("mtxe_mapper_anchor")) { g_open = false; Log("controller mappers: warning gone with its menu"); }
    if (!g_found || g_shown || PhotoActive() || PhotoBlocksInput()) return;
    // a menu that has been open for a moment, and no other box
    static const void* menu = nullptr;
    static DWORD since = 0;
    const void* m = EngineGamePaused() || GameInFrontEnd() || GameInPaddock() || NetMenuOpen() ? Element("current_menu") : nullptr;
    if (m != menu) { menu = m; since = GetTickCount(); }
    if (!m || GetTickCount() - since < 1500) return;
    if (Element("motox_system_error_backdrop") || Element("dialog_box_anchor")) { since = GetTickCount(); return; }
    g_shown = true;
    if (!g_cfg.mapperWarning) return;
    if (!GlobalInt(Crc("mtxe_mapper_popup"), 0)) { Log("controller mappers: no warning (menu scripts not installed, run Setup)"); return; }
    g_open = true;
    Log("controller mappers: warning shown");
    EngineRunScript("mtxe_mapper_warning");
}

bool MapperOpen() { return g_open; }

bool __cdecl MTXE_MapperText(void*, void* script) {   // the message into the calling script's parameters
    using AddString_t = void(__fastcall*)(void* cstruct, void* edx, uint32_t name, const char* text);
    void* out = script ? *(void**)((uint8_t*)script + 0x14) : nullptr;
    if (!out) return false;
    std::lock_guard lock(g_mutex);
    ((AddString_t)0x411FE0)(out, nullptr, Crc("mapper_text"), g_text.c_str());
    return true;
}

bool __cdecl MTXE_MapperClosed(void* params, void*) {   // never = 1: Don't Show Again
    int never = 0;
    if (params) ((bool(__fastcall*)(void*, void*, uint32_t, int*, int))0x410D80)(params, nullptr, Crc("never"), &never, 0);
    g_open = false;
    Log("controller mappers: warning closed%s", never ? ", not to be shown again" : "");
    if (never) SettingsMapperWarningOff();
    return true;
}

void MapperTestShow() {
    static int n = 0;
    { std::lock_guard lock(g_mutex); g_text = n++ ? MapperHeldMessage({"DS4Windows"}) : MapperMessage({"DS4Windows", "Steam Input"}); }
    g_shown = false;
    g_found = true;
}
