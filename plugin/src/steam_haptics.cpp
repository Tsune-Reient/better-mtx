// Vibration of the Steam Controllers (see steam_haptics.h).
#include "steam_haptics.h"

#include <algorithm>
#include <cmath>

#include "log.h"

namespace {
constexpr int kMs = 60;   // one pulse train; the next one follows when it ends (new ones may queue up or cut in: neither matters so)
Uint16 Level(const HdGrip& g) { return (Uint16)(std::clamp(g.lo.amp + 0.6f * g.hi.amp, 0.0f, 1.0f) * 65535.0f); }
void Put16(std::vector<uint8_t>& v, size_t at, uint16_t x) { v[at] = (uint8_t)x; v[at + 1] = (uint8_t)(x >> 8); }
}  // namespace

SteamModel SteamModelOf(Uint16 vendor, Uint16 product) {
    if (vendor != 0x28DE) return SteamModel::None;
    switch (product) {
    case 0x1101: case 0x1102: case 0x1105: case 0x1106: case 0x1142: return SteamModel::Old;   // cable, Bluetooth, dongle
    case 0x1302: case 0x1303: case 0x1304: case 0x1305: return SteamModel::New;                // cable, Bluetooth, dongles
    default: return SteamModel::None;
    }
}

const HdTone& SteamLouder(const HdGrip& g) { return g.hi.amp > g.lo.amp ? g.hi : g.lo; }

SteamPulse SteamPulses(const HdTone& t, int ms) {
    SteamPulse p;
    if (t.amp <= 0) return p;
    const float period = 1e6f / std::clamp(t.hz, 20.0f, 1000.0f);
    const float on = std::clamp(t.amp, 0.0f, 1.0f) * std::min(period * 0.5f, 4000.0f);
    p.on = (uint16_t)std::max(on, 60.0f);
    p.off = (uint16_t)(period - p.on);
    p.count = (uint16_t)std::max(1L, std::lround(ms * 1000.0f / period));
    return p;
}

// { report 0, 0x8F, 8, side, on, off, count, gain dB }: the side is 1 = left, 0 = right on both models
std::vector<uint8_t> SteamOldReport(bool right, const SteamPulse& p) {
    std::vector<uint8_t> v(65);
    v[1] = 0x8F; v[2] = 8; v[3] = right ? 0 : 1;
    Put16(v, 4, p.on); Put16(v, 6, p.off); Put16(v, 8, p.count);
    return v;
}
std::vector<uint8_t> SteamNewReport(bool right, const SteamPulse& p) {
    std::vector<uint8_t> v(8);
    v[0] = 0x81; v[1] = right ? 0 : 1;
    Put16(v, 2, p.on); Put16(v, 4, p.off); Put16(v, 6, p.count);
    return v;
}

SteamHaptics::SteamHaptics(SDL_Gamepad* pad, SteamModel model, bool toneToo) : pad_(pad), model_(model) {
    if (model == SteamModel::New && toneToo) {
        const char* path = SDL_GetGamepadPath(pad);
        tone_ = path && out_.Open(path);
    }
    Log("  Steam Controller (%s): %s", model == SteamModel::New ? "2026" : "2015",
        model == SteamModel::Old ? "vibration through the trackpads" : tone_ ? "each grip by itself, engine tone on the right trackpad" : "each grip by itself");
}

bool SteamHaptics::Send(const HdGrip& left, const HdGrip& right) {
    const Uint64 now = SDL_GetTicks();
    if (model_ == SteamModel::New) {
        const Uint16 l = Level(left), r = Level(right);
        const bool ok = SDL_RumbleGamepad(pad_, l, r, l || r ? 250 : 0);
        if (tone_ && right.lo.amp > 0 && now >= toneNext_ && out_.Ready() && out_.Send(SteamNewReport(true, SteamPulses(right.lo, kMs)))) toneNext_ = now + kMs;
        return ok;
    }
    // Each of these may take the controller thread a few ms (the dongle): one per call, the sides in turn. Trains end by
    // themselves, so there is no stop to send.
    for (int i = 0; i < 2; ++i) {
        const bool side = i ? !rightNext_ : rightNext_;
        const HdTone& t = SteamLouder(side ? right : left);
        if (t.amp <= 0 || now < next_[side] || failures_ > 20) continue;
        const auto rep = SteamOldReport(side, SteamPulses(t, kMs));
        if (SDL_SendGamepadEffect(pad_, rep.data(), (int)rep.size())) failures_ = 0;
        else if (++failures_ <= 3) Log("Steam Controller: pulse not sent: %s", SDL_GetError());
        next_[side] = now + kMs;
        rightNext_ = !side;
        break;
    }
    return true;
}
