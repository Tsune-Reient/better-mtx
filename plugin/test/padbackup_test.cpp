// The backup of the player's controller settings (pad_backup.h) and setup's way back (RestoreRegistry), with two copies of the game on one PC.
// Never near the real registry: HKEY_CURRENT_USER is a hive file of its own for this program, loaded for it alone.
//   padbackup_test <empty folder>
#define main setup_main
#include "../setup/setup.cpp"
#undef main
#include "../src/pads.h"

static int g_bad = 0;
static void Check(bool ok, const char* what) { std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what); if (!ok) ++g_bad; }

static HKEY g_k;
static const char* const kMine[2] = {"4D545845-5041-4431-8001-4D5458450001", "4D545845-5041-4431-8001-4D5458450002"};
static const char* const kTheirs = "23EEB5E0-4AEC-11F1-8001-444553540000";
static void Str(const char* n, const char* v) { RegSetValueExA(g_k, n, 0, REG_SZ, (const BYTE*)v, (DWORD)std::strlen(v) + 1); }
static void Num(const char* n, DWORD v) { RegSetValueExA(g_k, n, 0, REG_DWORD, (const BYTE*)&v, sizeof v); }
static void Theirs() {   // as the game's own Config.exe leaves it
    Str("pad0", kTheirs); Str("pad1", "");
    for (int a = 0; a < ActionCount; ++a) { char n[16]; std::snprintf(n, sizeof n, "gp0_%d", a); Num(n, 100 + a); }
    RegDeleteValueA(g_k, "gp1_0");
    Num("resolution", 7);
}
static void PluginWrites() {   // main.cpp WritePadSettings
    for (int p = 0; p < 2; ++p) {
        char n[16];
        std::snprintf(n, sizeof n, "pad%d", p);
        Str(n, kMine[p]);
        for (int a = 0; a < ActionCount; ++a) { std::snprintf(n, sizeof n, "gp%d_%d", p, a); Num(n, a); }
    }
}
static std::string Dump() {
    std::string s;
    for (const char* n : {"pad0", "pad1", "gp0_0", "gp0_5", "gp1_0", "resolution"}) {
        char v[128]; DWORD sz = sizeof v, d = 0, ds = sizeof d;
        s += std::string(n) + "=";
        if (RegGetValueA(g_k, nullptr, n, RRF_RT_REG_SZ, nullptr, v, &sz) == ERROR_SUCCESS) s += v;
        else if (RegGetValueA(g_k, nullptr, n, RRF_RT_REG_DWORD, nullptr, &d, &ds) == ERROR_SUCCESS) s += std::to_string(d);
        else s += "-";
        s += " ";
    }
    return s;
}
static PadBackup GameStart(const std::string& game) {
    const PadBackup b = BackupPadSettings(g_k, game + "\\BetterMTX.regbackup.txt", "Original values", ActionCount);
    PluginWrites();
    return b;
}
static void OldBadBackup(const std::string& game) {   // what 1.6 made in a second copy
    FILE* f = std::fopen((game + "\\BetterMTX.regbackup.txt").c_str(), "w");
    std::fprintf(f, "Original values\npad0=%s\ngp0_0=0\npad1=%s\n", kMine[0], kMine[1]);
    std::fclose(f);
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    const std::string dir = argv[1], a = dir + "\\A", b = dir + "\\B";
    for (const std::string& d : {a, b, dir + "\\Local"}) CreateDirectoryA(d.c_str(), nullptr);
    SetEnvironmentVariableA("LOCALAPPDATA", (dir + "\\Local").c_str());
    HKEY hive;
    if (RegLoadAppKeyA((dir + "\\test.hiv").c_str(), &hive, KEY_ALL_ACCESS, 0, 0) != ERROR_SUCCESS || RegOverridePredefKey(HKEY_CURRENT_USER, hive) != ERROR_SUCCESS) {
        std::printf("no registry of its own: not tested\n");
        return 2;
    }
    HKEY none;
    if (RegOpenKeyExA(HKEY_CURRENT_USER, "Software", 0, KEY_READ, &none) == ERROR_SUCCESS) { std::printf("the hive isn't empty (or it is the real one): not tested\n"); return 2; }
    RegCreateKeyExA(HKEY_CURRENT_USER, kSettingsKey, 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &g_k, nullptr);
    const std::string fa = a + "\\BetterMTX.regbackup.txt", fb = b + "\\BetterMTX.regbackup.txt";

    Theirs();
    const std::string theirs = Dump(), cleared = "pad0=- pad1=- gp0_0=- gp0_5=- gp1_0=- resolution=7 ";
    std::printf("theirs: %s\n", theirs.c_str());
    Check(GameStart(a) == PadBackup::Made && Exists(fa), "first copy: the player's values kept");
    Check(GameStart(a) == PadBackup::Kept, "first copy again: the same backup");
    Check(GameStart(b) == PadBackup::NotTheirs && !Exists(fb), "second copy: no backup of the plugin's own values");
    OldBadBackup(b);
    Check(GameStart(b) == PadBackup::NotTheirs && !Exists(fb), "second copy: a bad backup from before goes");

    RestoreRegistry(b);
    Check(Dump() == cleared, "second copy removed first: the plugin's values gone, nothing else touched");
    Check(GameStart(a) == PadBackup::Kept, "first copy still runs");
    RestoreRegistry(a);
    Check(Dump() == theirs && !Exists(fa), "first copy removed: the player's own values back");

    Check(GameStart(a) == PadBackup::Made && GameStart(b) == PadBackup::NotTheirs, "both again");
    RestoreRegistry(a);
    Check(Dump() == theirs, "first copy removed first: the player's own values back");
    Check(GameStart(b) == PadBackup::Made, "second copy started after that: now it keeps them");
    RestoreRegistry(b);
    Check(Dump() == theirs, "and gives them back");

    PluginWrites();
    OldBadBackup(b);
    RestoreRegistry(b);
    Check(Dump() == cleared && !Exists(fb), "removed with a bad backup from before: cleared, not the virtual pads again");
    Theirs();
    RestoreRegistry(b);
    Check(Dump() == theirs, "no backup and the player's values: left alone");

    RegCloseKey(g_k);
    RegOverridePredefKey(HKEY_CURRENT_USER, nullptr);
    RegCloseKey(hive);
    std::printf(g_bad ? "%d FAILED\n" : "all passed\n", g_bad);
    return g_bad != 0;
}
