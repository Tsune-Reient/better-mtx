#pragma once
#include <SDL3/SDL.h>

#include <memory>
#include <vector>

#include "hid_rumble.h"
#include "switch_hd.h"

// Steam Controllers (1.6; user 2026-12-26: "support for steam controller? it has hd rumble too and gyro"). SDL reads both
// (buttons, sticks, triggers, gyro); this is their vibration. Formats: SDL's Steam drivers and Linux' hid-steam.c.
//  * 2026 model: a motor in each grip, driven separately through SDL. toneToo ([Vibration] SteamHaptics=2, experimental):
//    the engine as a pulse train on the right trackpad, its pitch following the revs.
//  * 2015 model: SDL has no vibration for it. Its trackpad actuators play pulse trains: pitch by the period, strength by
//    how long each pulse is.
struct SteamPulse { uint16_t on = 0, off = 0, count = 0; };             // microseconds, microseconds, how many
SteamPulse SteamPulses(const HdTone& t, int ms);
const HdTone& SteamLouder(const HdGrip& g);
std::vector<uint8_t> SteamOldReport(bool right, const SteamPulse& p);   // 65 bytes: feature report for SDL_SendGamepadEffect
std::vector<uint8_t> SteamNewReport(bool right, const SteamPulse& p);   // 8 bytes: output report

enum class SteamModel { None, Old, New };
SteamModel SteamModelOf(Uint16 vendor, Uint16 product);

class SteamHaptics : public HdSink {   // SDL thread only
public:
    SteamHaptics(SDL_Gamepad* pad, SteamModel model, bool toneToo);
    bool Send(const HdGrip& left, const HdGrip& right) override;
private:
    SDL_Gamepad* pad_;
    SteamModel model_;
    HidOut out_;
    bool tone_ = false, rightNext_ = true;
    Uint64 next_[2] = {}, toneNext_ = 0;
    int failures_ = 0;
};
