// Checks hid_rumble.cpp and switch_hd.h without a controller: HD Rumble encoding against rows of SDL's table, the reports built
// by Windows' own HID parser from made-up controller descriptions, and what the HID devices on this PC would get. Sends nothing.
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "../src/hid_rumble.h"
#include "../src/switch_hd.h"

#include <hidpi.h>
#include <setupapi.h>

static int g_bad = 0;
static void Check(bool ok, const char* what) { std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what); if (!ok) ++g_bad; }

// Windows' preparsed data, as hidapi's descriptor code documents it.
#pragma pack(push, 1)
struct Cap {
    USHORT page; UCHAR id, bitPos; USHORT size, count, bytePos, bitCount; ULONG bitField; USHORT nextByte, link, linkPage, linkUsage;
    UCHAR flags, r1[3]; UCHAR tokens[32];
    USHORT usage, usage2, s1, s2, d1, d2, data, data2;
    UCHAR hasNull, r2[3]; LONG logMin, logMax, phyMin, phyMax; ULONG units, unitsExp;
};
struct Info { USHORT first, n, last, bytes; };
struct Head { char magic[8]; USHORT usage, page, r[2]; Info info[3]; USHORT linkAt, links; };
struct Link { USHORT usage, page, parent, children, next, first; ULONG type; };
#pragma pack(pop)
static_assert(sizeof(Cap) == 104 && sizeof(Head) == 44 && sizeof(Link) == 16);

struct Field { USHORT page, usage; UCHAR id; int bits, count; LONG max; };
static std::vector<UCHAR> Blob(const std::vector<Field>& fs) {
    std::vector<UCHAR> b(sizeof(Head) + fs.size() * sizeof(Cap) + sizeof(Link));
    auto* h = (Head*)b.data();
    std::memcpy(h->magic, "HidP KDR", 8);
    h->usage = 5; h->page = 1;
    int bit = 8;
    USHORT i = 0;
    for (const Field& f : fs) {
        Cap& c = ((Cap*)(b.data() + sizeof(Head)))[i];
        c.page = f.page; c.id = f.id; c.bitPos = (UCHAR)(bit % 8); c.size = (USHORT)f.bits; c.count = (USHORT)f.count;
        c.bytePos = (USHORT)(bit / 8); c.bitCount = (USHORT)(f.bits * f.count); c.bitField = 2;
        c.nextByte = (USHORT)((bit + f.bits * f.count + 7) / 8);
        c.linkPage = 1; c.linkUsage = 5; c.flags = 8;   // absolute value
        c.usage = c.usage2 = f.usage; c.data = c.data2 = i; c.logMax = f.max;
        bit += f.bits * f.count;
        if (f.bits == 4) bit += 4;   // padding after the four enable bits
        ++i;
    }
    h->info[1] = {0, i, i, (USHORT)((bit + 7) / 8)};
    h->info[2] = {i, 0, i, 0};
    h->linkAt = (USHORT)(fs.size() * sizeof(Cap));
    h->links = 1;
    auto* l = (Link*)(b.data() + sizeof(Head) + h->linkAt);
    l->usage = 5; l->page = 1; l->type = 1;
    return b;
}
static std::string Hex(const std::vector<uint8_t>& v) { std::string s; char t[4]; for (uint8_t x : v) { sprintf_s(t, "%02X ", x); s += t; } return s; }

static void Report(const char* name, const std::vector<Field>& fs, USHORT vendor, RumblePlan::Kind kind, const std::vector<uint8_t>& want) {
    auto b = Blob(fs);
    auto pp = (PHIDP_PREPARSED_DATA)b.data();
    std::string declared;
    const RumblePlan p = RumblePlanFor(pp, vendor, &declared);
    std::vector<uint8_t> r;
    const bool built = RumbleReport(p, pp, 1.0f, 0.5f, r);
    std::printf("      %s: declared%s\n      strong 100 %%, weak 50 %% -> %s\n", name, declared.c_str(), built ? Hex(r).c_str() : "(nothing)");
    Check(p.kind == kind && built == (kind != RumblePlan::None) && (!built || r == want), name);
}

int main() {
    // SDL: both tones 150 Hz = high 0x0074, low 0x3D; rows of its amplitude tables {amplitude, high, low}
    static const struct { int a, hi, lo; } kRows[] = {{514, 0x02, 0x8040}, {775, 0x04, 0x0041}, {2192, 0x10, 0x0044}, {7372, 0x1e, 0x8047},
        {7698, 0x20, 0x0048}, {11369, 0x32, 0x804c}, {15067, 0x40, 0x0050}, {30134, 0x80, 0x0060}, {47491, 0xaa, 0x806a}, {65535, 0xc8, 0x0072}};
    int off = 0;
    for (const auto& r : kRows) {
        uint8_t o[4];
        const float a = r.a / 65535.0f;
        HdEncode({{150, a}, {150, a}}, o);
        const int hi = o[1] & 0xFE, lo = (o[2] & 0x80) << 8 | o[3];
        if (hi != r.hi || lo != r.lo || o[0] != 0x74 || (o[1] & 1) || (o[2] & 0x7F) != 0x3D) {
            ++off;
            std::printf("      amplitude %d: %02X %02X %02X %02X, table high %02X low %04X\n", r.a, o[0], o[1], o[2], o[3], r.hi, r.lo);
        }
    }
    Check(!off, "HD Rumble: tones and strengths as in SDL's table");
    uint8_t n[4];
    HdEncode({}, n);
    Check(n[0] == 0 && n[1] == 1 && n[2] == 0x40 && n[3] == 0x40, "HD Rumble: neutral when silent");
    bool legal = true;
    for (float hz = 1; hz < 3000; hz *= 1.1f)
        for (float a = 0; a < 3; a += 0.05f) { HdEncode({{hz, a}, {hz, a}}, n); legal &= (n[1] & 0xFE) <= 0xC8 && n[3] <= 0x72; }
    Check(legal, "HD Rumble: never above the safe strength");

    const auto jc = JoyConPair::Packet({{}, {150, 1}}, {}, 0x21);
    Check(jc.size() == 10 && jc[0] == 0x10 && jc[1] == 1 && jc[4] == 0x3D && jc[5] == 0x72 && jc[6] == 0 && jc[7] == 1 && jc[8] == 0x40 && jc[9] == 0x40,
          "Joy-Cons: the left half's part first, the right one silent");
    Check(!JoyConPair::Open(), "Joy-Cons: none here, plain rumble");
    const std::vector<Field> xbox = {{0x0F, 0x97, 3, 4, 1, 1}, {0x0F, 0x70, 3, 8, 4, 100}, {0x0F, 0x50, 3, 8, 1, 255}, {0x0F, 0xA7, 3, 8, 1, 255}, {0x0F, 0x7C, 3, 8, 1, 255}};
    Report("a wireless pad with an Xbox pad's actuators", xbox, 0x3537, RumblePlan::Actuators, {3, 3, 0, 0, 100, 50, 0xFF, 0, 0});
    Report("two 16-bit motors (Stadia's way)", {{0x0F, 0x97, 5, 16, 2, 65535}}, 0x1234, RumblePlan::Actuators, {5, 0xFF, 0xFF, 0x00, 0x80});
    Report("8BitDo with report 5", {{0xFF00, 0x01, 5, 8, 4, 255}}, 0x2DC8, RumblePlan::EightBitDo, {5, 255, 128, 0, 0});
    Report("another maker's report 5: left alone", {{0xFF00, 0x01, 5, 8, 4, 255}}, 0x1234, RumblePlan::None, {});
    Report("a pad with only player lights: left alone", {{0x08, 0x4B, 1, 8, 1, 255}}, 0x2DC8, RumblePlan::None, {});

    Check(!HidRumble::Open(nullptr, 0x1234, 0x5678) && !HidRumble::Open("XInput#0", 0x1234, 0x5678), "a controller that isn't there: no rumble, no crash");
    std::printf("\nHID devices on this PC with output reports (nothing is sent):\n");
    GUID hid;
    HidD_GetHidGuid(&hid);
    HDEVINFO set = SetupDiGetClassDevsA(&hid, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    SP_DEVICE_INTERFACE_DATA ifd{sizeof ifd};
    for (DWORD i = 0; SetupDiEnumDeviceInterfaces(set, nullptr, &hid, i, &ifd); ++i) {
        alignas(8) char buf[1024];
        auto* det = (SP_DEVICE_INTERFACE_DETAIL_DATA_A*)buf;
        det->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_A);
        if (!SetupDiGetDeviceInterfaceDetailA(set, &ifd, det, sizeof buf, nullptr, nullptr)) continue;
        HANDLE h = CreateFileA(det->DevicePath, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) continue;
        HIDD_ATTRIBUTES at{sizeof at};
        PHIDP_PREPARSED_DATA pp = nullptr;
        if (HidD_GetAttributes(h, &at) && HidD_GetPreparsedData(h, &pp)) {
            std::string d;
            HIDP_CAPS c{};
            HidP_GetCaps(pp, &c);
            const RumblePlan p = RumblePlanFor(pp, at.VendorID, &d);
            if (!d.empty()) std::printf("  %04X:%04X (%02X/%02X) %s:%s\n", at.VendorID, at.ProductID, c.UsagePage, c.Usage,
                                        p.kind == RumblePlan::None ? "no rumble" : "RUMBLE", d.substr(0, 160).c_str());
            HidD_FreePreparsedData(pp);
        }
        CloseHandle(h);
    }
    SetupDiDestroyDeviceInfoList(set);
    std::printf("\n%s\n", g_bad ? "FAILED" : "all passed");
    return g_bad;
}
