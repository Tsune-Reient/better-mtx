// See hid_rumble.h.
#include "hid_rumble.h"

#include <hidpi.h>
#include <setupapi.h>

#include <algorithm>
#include <cmath>
#include <cstring>

#include "log.h"

namespace {

constexpr USAGE kPagePid = 0x0F, kMagnitude = 0x70, kEnable = 0x97, kDuration = 0x50;
constexpr ULONGLONG kEveryMs = 30, kRefreshMs = 800;   // Bluetooth LE isn't flooded; a report runs 2.5 s

std::vector<HIDP_VALUE_CAPS> OutputValues(PHIDP_PREPARSED_DATA pp, const HIDP_CAPS& c) {
    USHORT n = c.NumberOutputValueCaps;
    std::vector<HIDP_VALUE_CAPS> v(n);
    if (!n || HidP_GetValueCaps(HidP_Output, v.data(), &n, pp) != HIDP_STATUS_SUCCESS) n = 0;
    v.resize(n);
    return v;
}

struct Device {
    HANDLE h = INVALID_HANDLE_VALUE;
    PHIDP_PREPARSED_DATA pp = nullptr;
    HIDD_ATTRIBUTES at{sizeof(HIDD_ATTRIBUTES)};
    Device() = default;
    Device(const Device&) = delete;
    Device& operator=(const Device&) = delete;
    ~Device() { if (pp) HidD_FreePreparsedData(pp); if (h != INVALID_HANDLE_VALUE) CloseHandle(h); }
    bool Open(const char* path, DWORD access) {
        h = CreateFileA(path, access, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
        return h != INVALID_HANDLE_VALUE && HidD_GetAttributes(h, &at) && HidD_GetPreparsedData(h, &pp);
    }
};

std::vector<std::string> HidPaths() {
    std::vector<std::string> out;
    GUID hid;
    HidD_GetHidGuid(&hid);
    HDEVINFO set = SetupDiGetClassDevsA(&hid, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (set == INVALID_HANDLE_VALUE) return out;
    SP_DEVICE_INTERFACE_DATA ifd{sizeof ifd};
    for (DWORD i = 0; SetupDiEnumDeviceInterfaces(set, nullptr, &hid, i, &ifd); ++i) {
        alignas(8) char buf[1024];
        auto* det = (SP_DEVICE_INTERFACE_DETAIL_DATA_A*)buf;
        det->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_A);
        if (SetupDiGetDeviceInterfaceDetailA(set, &ifd, det, sizeof buf, nullptr, nullptr)) out.push_back(det->DevicePath);
    }
    SetupDiDestroyDeviceInfoList(set);
    return out;
}

}  // namespace

RumblePlan RumblePlanFor(PHIDP_PREPARSED_DATA pp, USHORT vendor, std::string* declared) {
    RumblePlan p;
    HIDP_CAPS c{};
    if (HidP_GetCaps(pp, &c) != HIDP_STATUS_SUCCESS) return p;
    bool report5 = false;
    auto note = [&](UCHAR id, USAGE page, USAGE usage, int count, int bits) {
        report5 |= id == 5;
        char t[64];
        sprintf_s(t, " [%u: %04X/%04X %dx%d bit]", id, page, usage, count, bits);
        if (declared && declared->size() < 600) *declared += t;
    };
    for (const HIDP_VALUE_CAPS& v : OutputValues(pp, c)) {
        const USAGE usage = v.IsRange ? v.Range.UsageMin : v.NotRange.Usage;
        note(v.ReportID, v.UsagePage, usage, v.ReportCount, v.BitSize);
        if (v.UsagePage != kPagePid || v.IsRange || (v.BitSize != 8 && v.BitSize != 16)) continue;
        // four: left trigger, right trigger, strong, weak (Xbox); two: strong, weak
        const bool magnitude = usage == kMagnitude && (v.ReportCount == 4 || v.ReportCount == 2);
        const bool actuators = usage == kEnable && v.ReportCount == 2;   // the motors' strengths right in it (Stadia)
        if (p.kind == RumblePlan::None && (magnitude || actuators)) {
            p.kind = RumblePlan::Actuators;
            p.report = v.ReportID;
            p.magUsage = usage;
            p.magLink = v.LinkCollection;
            p.magCount = v.ReportCount;
            p.magBits = v.BitSize;
            const LONG full = v.BitSize == 8 ? 0xFF : 0xFFFF;
            p.magMax = v.LogicalMax > 0 && v.LogicalMax <= full ? v.LogicalMax : full;   // (65535 in 2 bytes reads as -1)
        }
    }
    USHORT n = c.NumberOutputButtonCaps;
    std::vector<HIDP_BUTTON_CAPS> b(n);
    if (n && HidP_GetButtonCaps(HidP_Output, b.data(), &n, pp) == HIDP_STATUS_SUCCESS)
        for (USHORT i = 0; i < n; ++i) note(b[i].ReportID, b[i].UsagePage, b[i].IsRange ? b[i].Range.UsageMin : b[i].NotRange.Usage, 1, 1);
    p.length = c.OutputReportByteLength;
    if (p.kind == RumblePlan::None && vendor == 0x2DC8 && report5 && p.length >= 5) {
        p.kind = RumblePlan::EightBitDo;
        p.report = 5;
    }
    return p;
}

bool RumbleReport(const RumblePlan& p, PHIDP_PREPARSED_DATA pp, float strong, float weak, std::vector<uint8_t>& out) {
    strong = std::clamp(strong, 0.0f, 1.0f);
    weak = std::clamp(weak, 0.0f, 1.0f);
    out.assign(p.length, 0);
    if (p.kind == RumblePlan::None || out.size() < 2) return false;
    out[0] = p.report;
    if (p.kind == RumblePlan::EightBitDo) {
        out[1] = (uint8_t)std::lround(strong * 255);
        out[2] = (uint8_t)std::lround(weak * 255);
        return true;
    }
    uint8_t mag[8] = {};   // little endian, p.magBits each
    const int first = p.magCount == 4 ? 2 : 0;
    for (int i = 0; i < 2; ++i) {
        const long v = std::lround((i ? weak : strong) * p.magMax);
        if (p.magBits == 8) mag[first + i] = (uint8_t)v;
        else { mag[(first + i) * 2] = (uint8_t)v; mag[(first + i) * 2 + 1] = (uint8_t)(v >> 8); }
    }
    PCHAR r = (PCHAR)out.data();
    const ULONG len = (ULONG)out.size();
    if (HidP_SetUsageValueArray(HidP_Output, kPagePid, p.magLink, p.magUsage, (PCHAR)mag, (USHORT)(p.magCount * p.magBits / 8), pp, r, len) !=
        HIDP_STATUS_SUCCESS) return false;
    if (p.magUsage == kMagnitude) {   // the rest of an Xbox pad's report, as far as this one has it (delay and repeat stay 0)
        HidP_SetUsageValue(HidP_Output, kPagePid, 0, kEnable, 3, pp, r, len);      // the two grip motors
        HidP_SetUsageValue(HidP_Output, kPagePid, 0, kDuration, 0xFF, pp, r, len); // x 10 ms; refreshed long before
    }
    return true;
}

HidRumble* HidRumble::Open(const char* path, USHORT vendor, USHORT product) {
    std::vector<std::string> use;   // the controller's own path first, then others with its ids (a pad can have several parts)
    std::string declared, own = path ? path : "";
    int devices = 0;
    auto look = [&](const std::string& s) {
        Device d;
        if (!d.Open(s.c_str(), 0) || d.at.VendorID != vendor || d.at.ProductID != product) return;
        ++devices;
        if (RumblePlanFor(d.pp, vendor, &declared).kind != RumblePlan::None) use.push_back(s);
    };
    if (!own.empty()) look(own);
    const bool exact = !use.empty();
    if (!exact)
        for (const std::string& s : HidPaths())
            if (_stricmp(s.c_str(), own.c_str())) look(s);
    if (use.empty()) {
        Log("  own rumble: not possible, the controller declares no vibration command (%d HID parts, output reports:%s)", devices,
            declared.empty() ? " none" : declared.c_str());
        return nullptr;
    }
    if (!exact && use.size() > 1) { Log("  own rumble: %zu controllers with these ids, can't tell which is which", use.size()); return nullptr; }
    auto* r = new HidRumble;
    if (!r->out_.Open(use[0].c_str()) || !HidD_GetPreparsedData(r->out_.Handle(), &r->pp_)) {
        Log("  own rumble: can't open the controller (%lu)", GetLastError());
        delete r;
        return nullptr;
    }
    r->plan_ = RumblePlanFor(r->pp_, vendor);
    Log("  own rumble: yes, %s (report %u, %u bytes; declared:%s)",
        r->plan_.kind == RumblePlan::EightBitDo ? "8BitDo's command" : "the standard actuators it declares", r->plan_.report, r->plan_.length,
        declared.c_str());
    return r;
}

HidRumble::~HidRumble() {
    if (pp_ && (sent_[0] != 0 || sent_[1] != 0)) {   // leave the motors off
        out_.Wait(100);
        if (out_.Ready() && Start(0, 0)) out_.Wait(100);
    }
    if (pp_) HidD_FreePreparsedData(pp_);
}

void HidRumble::Set(float strong, float weak) { want_[0] = strong; want_[1] = weak; }

bool HidRumble::Start(float strong, float weak) {
    last_ = GetTickCount64();
    if (!RumbleReport(plan_, pp_, strong, weak, buf_) || !out_.Send(buf_)) return false;
    sent_[0] = strong; sent_[1] = weak;
    return true;
}

void HidRumble::Pump() {
    bool lost = false;
    if (!out_.Ready(&lost)) return;
    if (lost) sent_[0] = sent_[1] = -1;   // not there: again
    const ULONGLONG since = GetTickCount64() - last_;
    const bool changed = want_[0] != sent_[0] || want_[1] != sent_[1], on = want_[0] > 0 || want_[1] > 0;
    if (since >= kEveryMs && (changed || (on && since >= kRefreshMs))) Start(want_[0], want_[1]);
}

bool HidOut::Open(const char* path) {
    h_ = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
    if (h_ == INVALID_HANDLE_VALUE) { h_ = nullptr; return false; }
    PHIDP_PREPARSED_DATA pp = nullptr;
    HIDP_CAPS c{};
    if (HidD_GetPreparsedData(h_, &pp)) { HidP_GetCaps(pp, &c); HidD_FreePreparsedData(pp); }
    length_ = c.OutputReportByteLength;
    ov_.hEvent = CreateEventA(nullptr, TRUE, FALSE, nullptr);
    return ov_.hEvent && length_;
}

HidOut::~HidOut() {
    if (busy_ && !HasOverlappedIoCompleted(&ov_)) {
        DWORD n;
        CancelIoEx(h_, &ov_);
        GetOverlappedResult(h_, &ov_, &n, TRUE);
    }
    if (ov_.hEvent) CloseHandle(ov_.hEvent);
    if (h_) CloseHandle(h_);
}

void HidOut::Failed(DWORD e) {
    if (failures_++ < 3) Log("own rumble: write failed (%lu)", e);
    if (e == ERROR_DEVICE_NOT_CONNECTED || failures_ > 20) dead_ = true;
}

bool HidOut::Ready(bool* lost) {
    if (dead_) return false;
    if (!busy_) return true;
    if (!HasOverlappedIoCompleted(&ov_)) return false;
    DWORD n = 0;
    busy_ = false;
    if (GetOverlappedResult(h_, &ov_, &n, FALSE)) { failures_ = 0; return true; }
    Failed(GetLastError());
    if (lost) *lost = true;
    return !dead_;
}

bool HidOut::Send(const std::vector<uint8_t>& report) {
    if (!Ready() || report.size() > length_) return false;
    buf_ = report;
    buf_.resize(length_);
    HANDLE ev = ov_.hEvent;
    ov_ = {};
    ov_.hEvent = ev;
    ResetEvent(ev);
    if (!WriteFile(h_, buf_.data(), (DWORD)buf_.size(), nullptr, &ov_) && GetLastError() != ERROR_IO_PENDING) { Failed(GetLastError()); return false; }
    busy_ = true;
    return true;
}

std::shared_ptr<JoyConPair> JoyConPair::Open() {
    std::vector<std::string> path[2];
    for (const std::string& s : HidPaths()) {
        Device d;
        if (d.Open(s.c_str(), 0) && d.at.VendorID == 0x057E && (d.at.ProductID == 0x2006 || d.at.ProductID == 0x2007))
            path[d.at.ProductID - 0x2006].push_back(s);
    }
    if (path[0].size() != 1 || path[1].size() != 1) {
        Log("  Joy-Con HD Rumble: no, %zu left and %zu right ones: plain rumble", path[0].size(), path[1].size());
        return nullptr;
    }
    auto p = std::make_shared<JoyConPair>();
    for (int i = 0; i < 2; ++i)
        if (!p->half_[i].Open(path[i][0].c_str())) { Log("  Joy-Con HD Rumble: can't open one (%lu): plain rumble", GetLastError()); return nullptr; }
    Log("  Joy-Con HD Rumble: yes, to each half");
    return p;
}

std::vector<uint8_t> JoyConPair::Packet(const HdGrip& left, const HdGrip& right, uint8_t number) {
    std::vector<uint8_t> p(10);   // { 0x10, number, left, right }: each half plays its own part
    p[0] = 0x10;
    p[1] = number & 0x0F;
    HdEncode(left, &p[2]);
    HdEncode(right, &p[6]);
    return p;
}

bool JoyConPair::Send(const HdGrip& left, const HdGrip& right) {
    bool lost = false;
    for (HidOut& h : half_) if (!h.Dead() && !h.Ready(&lost)) return false;
    const auto p = Packet(left, right, number_++);
    bool ok = !lost;   // a lost one may have been the stop: once more
    for (HidOut& h : half_) if (!h.Dead()) ok &= h.Send(p);
    on_ = left.lo.amp > 0 || left.hi.amp > 0 || right.lo.amp > 0 || right.hi.amp > 0;
    return ok;
}

JoyConPair::~JoyConPair() {
    if (!on_) return;
    for (HidOut& h : half_) h.Wait(50);
    Send({}, {});
    for (HidOut& h : half_) h.Wait(50);
}
