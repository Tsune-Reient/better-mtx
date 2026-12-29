#include "engine.h"
#include "sharpen.h"
#include <algorithm>
#include <cstring>
#include <iterator>
#include <vector>

namespace {
#include "effects.h"

constexpr char settings[] = "Software\\Aspyr Media\\MTX: MotoTrax\\Settings";
constexpr uint32_t value = 0xe288a7cb; // QB checksum of 'value'

int ReadSetting(const char* name, int fallback, int maximum) {
    DWORD setting, size = sizeof(setting);
    if (RegGetValueA(HKEY_CURRENT_USER, settings, name, RRF_RT_REG_DWORD, nullptr, &setting, &size) != ERROR_SUCCESS ||
        setting > DWORD(maximum)) return fallback;
    return int(setting);
}

bool ReturnIndex(BYTE* script, int index) {
    void* out = *reinterpret_cast<void**>(script + 0x14);
    ThisCall<void>(0x4121b0, out, value, index);
    return true;
}

bool ReadScale(void*, BYTE* script) { return ReturnIndex(script, SupersamplingScale() - 1); }
bool ReadSharp(void*, BYTE* script) { return ReturnIndex(script, std::max(0, sharpening)); }

bool WriteSharp(void* params, BYTE*) {
    if (sharpening < 0) return false;
    int index;
    if (!ThisCall<bool>(0x410d80, params, value, &index, 0) || index < 0 || index > 10) return false;
    if (RegSetKeyValueA(HKEY_CURRENT_USER, settings, "sharpening", REG_DWORD, &index, sizeof(index)) != ERROR_SUCCESS)
        return false;
    sharpening = index;
    return true;
}

void OnScaledDevice(IDirect3DDevice9* device, HWND window) {
    sharpening = ReadSetting("sharpening", 0, 10);
    InstallSharpening(device, window);
}

bool WriteScale(void* params, BYTE*) {
    int index;
    if (!ThisCall<bool>(0x410d80, params, value, &index, 0) || index < 0 || index > 3) return false;
    const DWORD scale = index + 1;
    return RegSetKeyValueA(HKEY_CURRENT_USER, settings, "supersampling", REG_DWORD, &scale, sizeof(scale)) == ERROR_SUCCESS;
}

int ParseMenu(const char* path, BYTE* bytes, int reload, int names) {
    constexpr uintptr_t parse = 0x40d0a0;
    if (lstrcmpiA(path, "scripts\\MotoX\\MotoxMenusMain.qb"))
        return CdeclCall<int>(parse, path, bytes, reload, names);
    const int size = CdeclCall<int>(0x55e540, path);
    if (size < int(sizeof(effects))) return CdeclCall<int>(parse, path, bytes, reload, names);
    auto end = bytes + size;
    auto page = std::search(bytes, end, std::begin(effects), std::end(effects));
    if (page == end) return CdeclCall<int>(parse, path, bytes, reload, names);

    // Register here, not at BetterMTX's own 0x4fe93d registration hook.
    struct Command { const char* name; bool (*run)(void*, BYTE*); };
    static constexpr Command commands[] = {
        {"MTXSSRead", ReadScale}, {"MTXSSWrite", WriteScale},
        {"MTXSharpRead", ReadSharp}, {"MTXSharpWrite", WriteSharp}
    };
    CdeclCall<void>(0x409680, commands, unsigned(std::size(commands)));
    std::vector<BYTE> menu;
    // MTX parses the menu before CreateDevice. Only a successful scaled device enables writes.
    const bool active = SupersamplingScale() > 1;
    menu.reserve(size + sizeof(scaleList) + sizeof(scaleRow) + (active ? sizeof(sharpList) + sizeof(sharpRow) : 0));
    menu.insert(menu.end(), bytes, page);
    menu.insert(menu.end(), std::begin(scaleList), std::end(scaleList));
    if (active) menu.insert(menu.end(), std::begin(sharpList), std::end(sharpList));
    menu.insert(menu.end(), page, page + beforeDone);
    menu.insert(menu.end(), std::begin(scaleRow), std::end(scaleRow));
    if (active) menu.insert(menu.end(), std::begin(sharpRow), std::end(sharpRow));
    menu.insert(menu.end(), page + beforeDone, end);
    return CdeclCall<int>(parse, path, menu.data(), reload, names);
}
}

int SupersamplingScale() {
    // Check after ASI loading: BetterMTX supplies the high-resolution loading-bar fix.
    if (!GetModuleHandleA("BetterMTX.asi")) return 1;
    return std::max(1, ReadSetting("supersampling", 1, 4));
}

BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, void*) {
    if (reason != DLL_PROCESS_ATTACH || !SupportedGame()) return TRUE;
    DisableThreadLibraryCalls(module);
    if (std::memcmp(reinterpret_cast<void*>(0x409667), "\xe8\x34\x3a\x00\x00", 5)) return TRUE;
    InstallSupersampling(OnScaledDevice);
    RedirectCall(0x409667, ParseMenu);
    return TRUE;
}
