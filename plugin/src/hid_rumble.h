#pragma once
#include <windows.h>
#include <hidsdi.h>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "switch_hd.h"

// Rumble for controllers SDL has none for (1.6; report 2026-12: 8BitDo Ultimate 2C over Bluetooth, and unknown wireless pads).
// Only commands the controller itself declares in its HID description are sent, never a guess:
//  * Actuators: the standard force feedback output (page 0x0F: DC Enable Actuators, Magnitude...), as an Xbox controller has it
//    over Bluetooth and many wireless pads copy it.
//  * EightBitDo: vendor 2DC8 with an output report 5: { 5, strong, weak, 0, 0 }, as SDL does it for their other models.
// A pad that declares neither can't be made to rumble (Windows refuses reports a device doesn't declare); the log says what
// it does declare.
struct RumblePlan {
    enum Kind { None, Actuators, EightBitDo } kind = None;
    UCHAR report = 0;
    USHORT length = 0;                                   // output report, with its id
    USHORT magUsage = 0, magLink = 0, magCount = 0, magBits = 0;
    LONG magMax = 0;
};
RumblePlan RumblePlanFor(PHIDP_PREPARSED_DATA pp, USHORT vendor, std::string* declared = nullptr);
bool RumbleReport(const RumblePlan& p, PHIDP_PREPARSED_DATA pp, float strong, float weak, std::vector<uint8_t>& out);

class HidOut {   // output reports to one HID device, never waiting for it
public:
    ~HidOut();
    bool Open(const char* path);
    bool Ready(bool* lost = nullptr);                 // nothing on its way any more; lost: the last one didn't get there
    bool Send(const std::vector<uint8_t>& report);    // padded to the device's length
    void Wait(DWORD ms) { if (busy_) WaitForSingleObject(ov_.hEvent, ms); }
    bool Dead() const { return dead_; }
    HANDLE Handle() const { return h_; }
private:
    void Failed(DWORD e);
    HANDLE h_ = nullptr;
    OVERLAPPED ov_{};
    std::vector<uint8_t> buf_;
    USHORT length_ = 0;
    bool busy_ = false, dead_ = false;
    int failures_ = 0;
};

// The two halves SDL joins into one controller (Joy-Con, 2017): SDL refuses HD Rumble for the pair, so each half gets its
// packets directly. SDL has already switched their vibration on.
class JoyConPair : public HdSink {
public:
    static std::shared_ptr<JoyConPair> Open();        // null: not exactly one left and one right over Bluetooth
    ~JoyConPair() override;
    bool Send(const HdGrip& left, const HdGrip& right) override;
    static std::vector<uint8_t> Packet(const HdGrip& left, const HdGrip& right, uint8_t number);
private:
    HidOut half_[2];
    uint8_t number_ = 0;
    bool on_ = false;
};

class HidRumble {   // SDL thread only
public:
    // path: SDL's for this controller (may be null or no HID path: then the one HID device with these ids). Null: no rumble.
    static HidRumble* Open(const char* path, USHORT vendor, USHORT product);
    ~HidRumble();
    void Set(float strong, float weak);   // kept until changed
    void Pump();                          // every tick: sends what is due, never waits
private:
    HidRumble() = default;
    bool Start(float strong, float weak);
    HidOut out_;
    PHIDP_PREPARSED_DATA pp_ = nullptr;
    RumblePlan plan_;
    std::vector<uint8_t> buf_;
    float want_[2] = {}, sent_[2] = {};
    ULONGLONG last_ = 0;
};
