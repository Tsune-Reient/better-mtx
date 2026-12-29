#pragma once
// The player's own controller settings in the game's registry key (pad0 / pad1 and gpN_M), kept in BetterMTX.regbackup.txt before the plugin writes
// its own there (main.cpp). Setup's uninstall puts them back (setup.cpp), so both use this.
// With the mod in two copies of the game, the second one found the first one's values there and kept those as "the player's": its uninstall then put the
// plugin's virtual pads back (found 2026-12-30). Values that are the plugin's are never kept now, and a backup made of them counts as none.
#include <windows.h>

#include <cstdio>
#include <cstring>
#include <string>

inline const char* const kPadGuidPrefix = "4D545845-5041-4431-8001-4D545845";   // the plugin's virtual pads (dinput_wrap.cpp)
inline bool IsOurPad(const char* guid) { return !_strnicmp(guid, kPadGuidPrefix, std::strlen(kPadGuidPrefix)); }

// The registry has the plugin's values now (from this copy of the game or another).
inline bool RegistryHasOurPads(HKEY k) {
    for (const char* name : {"pad0", "pad1"}) {
        char v[128];
        DWORD sz = sizeof v;
        if (RegGetValueA(k, nullptr, name, RRF_RT_REG_SZ, nullptr, v, &sz) == ERROR_SUCCESS && IsOurPad(v)) return true;
    }
    return false;
}

// A backup that isn't the player's: made while another copy's values were there.
inline bool BackupHasOurPads(const std::string& path) {
    bool ours = false;
    if (FILE* f = std::fopen(path.c_str(), "r")) {
        char line[256];
        while (std::fgets(line, sizeof line, f))
            if ((!std::strncmp(line, "pad0=", 5) || !std::strncmp(line, "pad1=", 5)) && IsOurPad(line + 5)) ours = true;
        std::fclose(f);
    }
    return ours;
}

enum class PadBackup { Kept, Made, NotTheirs, Failed };
// Keeps the player's values the first time the plugin takes over. NotTheirs: only the plugin's are there, nothing to keep.
inline PadBackup BackupPadSettings(HKEY k, const std::string& path, const char* heading, int actions) {
    if (GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES) {
        if (!BackupHasOurPads(path)) return PadBackup::Kept;
        DeleteFileA(path.c_str());
    }
    if (RegistryHasOurPads(k)) return PadBackup::NotTheirs;
    FILE* f = std::fopen(path.c_str(), "w");
    if (!f) return PadBackup::Failed;
    std::fprintf(f, "%s\n", heading);
    for (int p = 0; p < 2; ++p) {
        char name[16], v[128];
        DWORD sz = sizeof v;
        std::snprintf(name, sizeof name, "pad%d", p);
        if (RegGetValueA(k, nullptr, name, RRF_RT_REG_SZ, nullptr, v, &sz) == ERROR_SUCCESS) std::fprintf(f, "%s=%s\n", name, v);
        for (int a = 0; a < actions; ++a) {
            DWORD d = 0;
            sz = sizeof d;
            std::snprintf(name, sizeof name, "gp%d_%d", p, a);
            if (RegGetValueA(k, nullptr, name, RRF_RT_REG_DWORD, nullptr, &d, &sz) == ERROR_SUCCESS) std::fprintf(f, "%s=%lu\n", name, d);
        }
    }
    std::fclose(f);
    return PadBackup::Made;
}
