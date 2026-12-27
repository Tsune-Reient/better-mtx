// Which controller mappers are at work (mapper.cpp shows the warning; plugin\test\mapper_test.cpp runs this alone).
// Drivers say nothing by themselves: ViGEmBus and HidHide stay loaded from their installation on. What counts:
//  * a virtual controller plugged into the ViGEm / SCP bus right now, whoever made it
//  * DS4Windows only together with one, or when it holds the controller: stopped it may keep it to itself (user's DualSense,
//    2026-12-26: stopped 40 minutes before, every open failed with a sharing violation until DS4Windows was closed)
//  * other mappers when they run (DSX writes to the DualSense itself, key mappers have no virtual controller)
//  * Steam Input by the controller SDL sees (pads.cpp); Steam itself only with a Steam Controller, which it takes for itself.
//    Steam merely running means nothing.
#include "mapper_scan.h"

#include <windows.h>
#include <initguid.h>
#include <devpkey.h>
#include <cfgmgr32.h>
#include <tlhelp32.h>

#include <algorithm>

#pragma comment(lib, "cfgmgr32.lib")

namespace {
struct Program { const wchar_t* exe; const char* name; bool needsVirtual; };
constexpr Program kPrograms[] = {
    {L"DS4Windows.exe", "DS4Windows", true},
    {L"DSX.exe", "DSX", false},
    {L"DualSenseX.exe", "DualSenseX", false},
    {L"reWASDEngine.exe", "reWASD", false},
    {L"BetterJoy.exe", "BetterJoy", false},
    {L"BetterJoyForCemu.exe", "BetterJoy", false},
    {L"x360ce.exe", "x360ce", false},
    {L"InputMapper.exe", "InputMapper", false},
    {L"JoyToKey.exe", "JoyToKey", false},
    {L"Xpadder.exe", "Xpadder", false},
    {L"antimicro.exe", "AntiMicro", false},
    {L"antimicrox.exe", "AntiMicroX", false},
    {L"JoyShockMapper.exe", "JoyShockMapper", false},
    {L"ControllerCompanion.exe", "Controller Companion", false},
};
void Add(std::vector<std::string>& v, const char* s) { if (std::find(v.begin(), v.end(), s) == v.end()) v.push_back(s); }
}  // namespace

bool MapperBusHasPads(const wchar_t* service) {
    ULONG n = 0;
    constexpr ULONG kFlags = CM_GETIDLIST_FILTER_SERVICE | CM_GETIDLIST_FILTER_PRESENT;
    if (CM_Get_Device_ID_List_SizeW(&n, service, kFlags) != CR_SUCCESS || n < 2) return false;
    std::vector<wchar_t> ids(n);
    if (CM_Get_Device_ID_ListW(service, ids.data(), n, kFlags) != CR_SUCCESS) return false;
    for (wchar_t* id = ids.data(); *id; id += wcslen(id) + 1) {
        DEVINST bus = 0, child = 0;
        if (CM_Locate_DevNodeW(&bus, id, CM_LOCATE_DEVNODE_NORMAL) == CR_SUCCESS && CM_Get_Child(&child, bus, 0) == CR_SUCCESS) return true;
    }
    return false;
}

std::vector<std::string> MapperScan(const MapperPads& pads, std::vector<std::string>* idle) {
    std::vector<std::string> out;
    const bool virt = MapperBusHasPads(L"ViGEmBus") || MapperBusHasPads(L"ScpVBus");
    bool steam = false;
    HANDLE h = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (h != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32W e{sizeof e};
        for (BOOL ok = Process32FirstW(h, &e); ok; ok = Process32NextW(h, &e)) {
            steam |= !_wcsicmp(e.szExeFile, L"steam.exe");
            for (const Program& p : kPrograms) {
                if (_wcsicmp(e.szExeFile, p.exe)) continue;
                if (!p.needsVirtual || virt) Add(out, p.name);
                else if (idle) Add(*idle, p.name);
            }
        }
        CloseHandle(h);
    }
    if (pads.steamInput) Add(out, "Steam Input");
    else if (pads.steamController && steam) Add(out, "Steam");
    if (virt && out.empty()) Add(out, "A virtual controller driver");
    return out;
}

bool MapperPadHeld(std::wstring* first) {
    static const GUID kHid = {0x4D1E55B2, 0xF16F, 0x11CF, {0x88, 0xCB, 0x00, 0x11, 0x11, 0x00, 0x00, 0x30}};
    ULONG n = 0;
    if (CM_Get_Device_Interface_List_SizeW(&n, const_cast<GUID*>(&kHid), nullptr, CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS || n < 2) return false;
    std::vector<wchar_t> list(n);
    if (CM_Get_Device_Interface_ListW(const_cast<GUID*>(&kHid), nullptr, list.data(), n, CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS) return false;
    bool held = false;
    for (const wchar_t* path = list.data(); *path; path += wcslen(path) + 1) {
        wchar_t id[MAX_DEVICE_ID_LEN] = {}, hw[1024] = {};
        DEVPROPTYPE type = 0;
        ULONG size = sizeof id;
        DEVINST dev = 0;
        if (CM_Get_Device_Interface_PropertyW(path, &DEVPKEY_Device_InstanceId, &type, (PBYTE)id, &size, 0) != CR_SUCCESS ||
            CM_Locate_DevNodeW(&dev, id, CM_LOCATE_DEVNODE_NORMAL) != CR_SUCCESS) continue;
        size = sizeof hw - 2 * sizeof(wchar_t);
        if (CM_Get_DevNode_Registry_PropertyW(dev, CM_DRP_HARDWAREID, nullptr, hw, &size, 0) != CR_SUCCESS) continue;
        bool pad = false;
        for (const wchar_t* h = hw; *h; h += wcslen(h) + 1) pad |= !_wcsicmp(h, L"HID_DEVICE_UP:0001_U:0005") || !_wcsicmp(h, L"HID_DEVICE_UP:0001_U:0004");
        if (!pad) continue;
        if (first && first->empty()) *first = path;
        HANDLE f = CreateFileW(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);   // no access asked: only the sharing counts
        if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
        else held |= GetLastError() == ERROR_SHARING_VIOLATION;
    }
    return held;
}

std::string MapperHeldMessage(const std::vector<std::string>& names) {
    const std::string who = names.empty() ? "Another program" : names[0];
    return who + " is holding your controller, so the game gets nothing from it.\\n\\nClose " + (names.empty() ? "that program" : who) +
           " completely. Pressing Stop in it may not be enough.\\n\\nThe controller works again a few seconds later.";
}

std::string MapperMessage(const std::vector<std::string>& names) {
    std::string s;
    for (size_t i = 0; i < names.size(); ++i) s += (i ? i + 1 == names.size() ? " and " : ", " : "") + names[i];
    // \n as the game's scripts write it
    return s + (names.size() > 1 ? " are" : " is") +
           " running and may take over your controller.\\n\\nVibration, button icons, lightbar, triggers, speaker and gyro may not "
           "work properly.\\n\\nFor full support, close " + (names.size() > 1 ? "them or turn them" : "it or turn it") + " off for this game.";
}
