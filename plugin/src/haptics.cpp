#include "haptics.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "config.h"
#include "discord.h"
#include "ds4_speaker.h"
#include "ds5_haptics.h"
#include "log.h"
#include "patches.h"
#include "switch_hd.h"

namespace {

// DualSense output state block as SDL_SendGamepadEffect expects it (SDL_hidapi_ps5.c, 47 bytes).
#pragma pack(push, 1)
struct DS5Effects {
    Uint8 enable1, enable2, rumbleRight, rumbleLeft, headphoneVol, speakerVol, micVol, audioEnable,
        micLight, audioMute;
    Uint8 triggerR[11];
    Uint8 triggerL[11];
    Uint8 unknown1[6];
    Uint8 ledFlags, unknown2[2], ledAnim, ledBrightness, padLights, ledR, ledG, ledB;
};
#pragma pack(pop)
static_assert(sizeof(DS5Effects) == 47);

constexpr Uint8 kDS5EnableTriggerR = 0x04, kDS5EnableTriggerL = 0x08;

// Zone-based trigger effects (Nielk1's DualSense trigger notes). strengths: 10 zones, 0 = off, 1..8.
void ZoneEffect(Uint8 out[11], Uint8 mode, const int strengths[10], Uint8 freq = 0) {
    std::memset(out, 0, 11);
    Uint16 mask = 0;
    Uint32 packed = 0;
    for (int z = 0; z < 10; ++z) {
        if (strengths[z] <= 0) continue;
        mask |= 1u << z;
        packed |= (Uint32)((std::min(strengths[z], 8) - 1) & 7) << (3 * z);
    }
    out[0] = mode;
    out[1] = mask & 0xFF; out[2] = mask >> 8;
    out[3] = packed & 0xFF; out[4] = (packed >> 8) & 0xFF; out[5] = (packed >> 16) & 0xFF; out[6] = (packed >> 24) & 0xFF;
    if (mode == 0x26) out[9] = freq;
}

void TriggerOff(Uint8 out[11]) { std::memset(out, 0, 11); out[0] = 0x05; }

Uint16 U16(float v) { return (Uint16)(std::clamp(v, 0.0f, 1.0f) * 65535.0f); }

void SendDS5Triggers(SDL_Gamepad* pad, HapticOutput& out, const Uint8 r[11], const Uint8 l[11], Uint64 now) {
    if (out.ds5Sent && !std::memcmp(r, out.ds5TriggerR, 11) && !std::memcmp(l, out.ds5TriggerL, 11)) return;
    if (out.ds5Sent && now - out.lastSend < 16) return;   // ~60 Hz cap
    DS5Effects fx{};
    fx.enable1 = kDS5EnableTriggerR | kDS5EnableTriggerL;
    std::memcpy(fx.triggerR, r, 11);
    std::memcpy(fx.triggerL, l, 11);
    if (!SDL_SendGamepadEffect(pad, &fx, sizeof fx)) {
        static int warned = 0;
        if (warned++ < 3) Log("DualSense trigger effect failed: %s", SDL_GetError());
    }
    std::memcpy(out.ds5TriggerR, r, 11);
    std::memcpy(out.ds5TriggerL, l, 11);
    out.ds5Sent = true;
    out.lastSend = now;
}

void SendRumble(SDL_Gamepad* pad, HapticOutput& out, Uint16 low, Uint16 high) {
    if (out.hid) out.hid->Set(low / 65535.0f, high / 65535.0f);
    else SDL_RumbleGamepad(pad, low, high, low || high ? 250 : 0);
}

// A motor with a weight on its shaft doesn't turn below a certain drive, and many wireless Xbox 360 style pads run it at one
// fixed low speed there. So: nothing at all, or from the point where it starts upwards.
float Drive(float level, float start) { return level < 0.02f ? 0.0f : start + (1.0f - start) * std::min(level, 1.0f); }

// The engine as two plain motors can tell it. The game's own engine loop keeps one pitch all ride long (x0.84, at a standstill as at
// 45 m/s: recorded 2026-12-29), so its "revs" say nothing, and a beat at a real engine's rate is a flat hum to motors that need 50 ms to
// follow (user: "unrealistic and static, there should be fluctuations with strengths while pressing gas"). So the revs are worked out
// from the bike: its speed through five gears, a slipping clutch from a standstill, wheelspin, the freed wheel in the air. On top an
// uneven beat of 2 to 5 a second that the two motors take in turns, and a slow drift, never the same twice.
void FeelEngine(const HapticInputs& in, HapticOutput& out, float gas, Uint64 now, float& small, float& big) {
    constexpr float kTop[5] = {8, 13, 19, 26, 40};   // m/s at full revs in each gear
    HapticOutput::Feel& e = out.feel;
    if (!e.at || now - e.at > 500) {   // a new ride, or back from a pause: the gear that fits
        e.gear = 0;
        while (e.gear < 4 && in.speed > kTop[e.gear] * 0.9f) ++e.gear;
        e.speed = in.speed;
        e.pull = 0;
        e.at = now;
    }
    const float dt = std::min((now - e.at) / 1000.0f, 0.05f);
    e.at = now;
    auto rnd = [&] { out.rng = out.rng * 1664525u + 1013904223u; return ((out.rng >> 8) & 0xFFFF) / 65535.0f; };
    auto follow = [&](float& v, float to, float tau) { v += (to - v) * (1 - std::exp(-dt / tau)); };
    if (dt > 0) {
        const float was = e.speed;
        follow(e.speed, in.speed, 0.06f);
        follow(e.pull, in.inAir ? 0.0f : std::clamp((e.speed - was) / dt, -20.0f, 20.0f), 0.12f);
    }
    if (!in.inAir && now - e.shiftAt > 450) {
        if (e.gear < 4 && gas > 0.05f && e.speed > kTop[e.gear] * 0.97f) { ++e.gear; e.shiftAt = now; ++e.shifts; }
        else if (e.gear > 0 && e.speed < kTop[e.gear - 1] * 0.70f) { --e.gear; e.shiftAt = now - 230; ++e.shifts; }   // down: no gap, the revs just jump up
    }
    float to = in.inAir ? 0.25f + 0.75f * gas
                        : std::max(e.speed / kTop[e.gear], 0.15f + gas * (e.gear ? 0.15f : 0.35f)) + 0.30f * gas * std::min(1.0f, in.slide[0] / 6.0f);
    if (!in.terrainValid) to = 0.2f + 0.8f * in.revs;   // no bike data: the sound's
    to = std::min(to, 1.0f);
    follow(e.rpm, to, to > e.rpm ? 0.10f : 0.16f);

    e.phase += dt * (2.2f + 3.0f * e.rpm);   // faster than about 5 a second, the weights smear it into a hum
    if (e.phase >= 1) {
        e.phase -= std::floor(e.phase);
        for (float& b : e.beat) b = 0.50f + 0.90f * rnd();
    }
    for (int m = 0; m < 2; ++m) {
        if (now >= e.driftNext[m]) { e.driftTo[m] = 2 * rnd() - 1; e.driftNext[m] = now + 180 + (Uint64)(320 * rnd()); }
        follow(e.drift[m], e.driftTo[m], 0.09f);
    }
    if (gas <= 0) return;
    const float wave = 0.5f - 0.5f * std::cos(6.2832f * e.phase);   // the big motor's stroke; the small one fills the gaps
    const float depth = 1.00f - 0.30f * e.rpm;                      // low revs: thumps; high: a rough buzz
    const float load = in.inAir ? 0.0f : std::clamp(0.45f + e.pull / 9.0f, 0.20f, 1.0f);   // how hard the engine works
    small = gas * (0.05f + 0.60f * e.rpm * std::sqrt(e.rpm)) * std::max(0.0f, 1 - 0.85f * depth * wave * e.beat[0]) * (1 + 0.45f * e.drift[0]);
    big = gas * (0.05f + 0.42f * load * (1.15f - 0.55f * e.rpm)) * (1 - depth + depth * 1.9f * wave * e.beat[1]) * (1 + 0.45f * e.drift[1]);
    if (now - e.shiftAt < 110) small = big = 0;           // the clutch is in...
    else if (now - e.shiftAt < 230) big += 0.40f * gas;   // ...and the next gear bites
}

bool SendHd(SDL_Gamepad* pad, HapticOutput& out, const HdGrip& left, const HdGrip& right) {
    if (out.hd) return out.hd->Send(left, right);
    Uint8 p[10] = {0x10};   // SwitchCommonOutputPacket_t: SDL numbers the packet
    HdEncode(left, p + 2);
    HdEncode(right, p + 6);
    return SDL_SendGamepadEffect(pad, p, sizeof p);
}

}  // namespace

void HapticsUpdate(SDL_Gamepad* pad, PadKind kind, const HapticInputs& in, HapticOutput& out) {
    Uint64 now = SDL_GetTicks();
    // Main menu: the riding demo behind it would drive the game rumble, engine and ground - all off.
    bool frontEnd = GameInFrontEnd();
    float grip = g_cfg.rumble && !frontEnd ? g_cfg.rumbleScale : 0.0f;   // [Vibration] Rumble / RumbleStrength
    float heavy = std::clamp(in.rumbleBig * grip, 0.0f, 1.0f);
    float light = std::clamp(in.rumbleSmall * grip, 0.0f, 1.0f);
    const float gameHeavy = heavy, gameLight = light;
    float g = frontEnd ? 0.0f : std::clamp(std::max(in.rumbleBig, in.rumbleSmall) * g_cfg.rumbleScale, 0.0f, 1.0f);   // game impacts only (drives trigger effects)

    // Shared feel signals (player 1 riding): engine firing phase, brake grind texture, terrain, landings.
    bool riding = in.onBike && !frontEnd;
    float t = in.throttle > 0.05f ? in.throttle : 0.0f;   // resting finger: nothing
    float b = in.brake > 0.10f ? in.brake : 0.0f;
    if (t > 0 || b > 0) out.lastPedal = now;
    // Ground and landings only while the player is riding: the bike's physics also runs in instant replays,
    // after the finish (CPU takes over) and in demo mode, with nobody on the controls.
    bool driven = riding && out.lastPedal && now - out.lastPedal < 3000;
    if (riding) {   // firing beat: rate follows the revs
        out.phase += 0.004f * (7.0f + 16.0f * in.revs);
        out.phase -= std::floor(out.phase);
    }
    float firing = out.phase < 0.35f ? 1.0f : 0.70f;
    if (now >= out.grindNext) {
        // Brake grind: rough, uneven texture refreshed every 15-35 ms, with an occasional hard bite.
        out.rng = out.rng * 1664525u + 1013904223u;
        float r = ((out.rng >> 8) & 0xFFFF) / 65535.0f;
        out.grind = (r > 0.88f) ? 1.6f : 0.30f + 0.40f * (r / 0.88f);   // grit 0.30..0.70, bite 1.6 (clear jolt)
        out.grindNext = now + 15 + ((out.rng >> 4) % 21);
    }
    if (now - out.noiseAt >= 25) {   // ground texture jitter
        out.rng = out.rng * 1664525u + 1013904223u;
        out.noise = 0.55f + 0.45f * ((out.rng >> 8) & 0xFFFF) / 65535.0f;
        out.noiseAt = now;
    }
    for (int w = 0; w < 2; ++w)
        out.bumpEnv[w] = std::max(out.bumpEnv[w] * 0.92f, std::min(1.0f, in.bump[w] * 50.0f));
    out.landEnv = std::max(out.landEnv * 0.94f, std::min(1.0f, driven ? in.landing / 8.0f : 0.0f));
    float terrGas = 0, terrBrk = 0;   // rear wheel -> gas, front wheel -> brake
    if (driven && in.terrainValid && !in.inAir) {
        float sp = std::min(1.0f, in.speed / 18.0f);   // ~65 km/h = full texture
        float slideR = std::min(1.0f, in.slide[0] / 4.0f), slideAny = std::min(1.0f, std::max(in.slide[0], in.slide[1]) / 4.0f);
        terrGas = 0.40f * in.rough[0] * sp * out.noise + 0.55f * out.bumpEnv[0] + 0.25f * slideR;
        terrBrk = 0.50f * in.rough[1] * sp * out.noise + 0.70f * out.bumpEnv[1] + 0.35f * slideAny;
    }
    // Grinding needs the wheels turning: light at a standstill (reverse), full from ~30 km/h.
    float moving = in.terrainValid ? 0.35f + 0.65f * std::min(1.0f, in.speed / 8.0f) : 1.0f;

    // Big-motor feel: engine, brake grind, ground and landings. Used by controllers without trigger motors
    // (Switch without HD Rumble, DualShock 3), and on Xbox One/Series for whatever is not on a trigger (gas or brake
    // mapped to a button). Each part has its own switch; [Vibration] Rumble is the game's own rumble only.
    bool bigGas = !in.triggerMotors || in.gasTrigger < 0, bigBrake = !in.triggerMotors || in.brakeTrigger < 0;
    // Xbox One / Series with impulse triggers: the grips get the DualShock's riding feel too (user 2026-12-21: "the
    // impulse triggers are only the ones working and not the grip rumble, can we make them shake too just like how
    // the dualshock did"); before, its grips carried only the game's own rumble.
    const bool xboxGrip = kind == PadKind::Xbox && in.triggerMotors;
    // Xbox 360 and generic pads: both motors, each for what it does best (user, 2026-12-29: "no rumble variance whatsoever ... no
    // rumble when idle, then only go and rumble when pressing gas ... small and big motor works together"). Before, the big
    // motor alone carried it all at 0.5 to 16 %. The DualShock 3's small motor is only on or off: it stays with the big one.
    const bool twoMotor = !in.triggerMotors && !out.hd && (kind == PadKind::Xbox || kind == PadKind::Other);
    bool bigKind = kind != PadKind::DualShock4 && kind != PadKind::DualSense && !xboxGrip && !twoMotor;
    if (riding && bigKind && (bigGas || bigBrake)) {   // engine/grind need a pedal; ground/landing need 'driven'
        float engine = 0, grind = 0;
        if (bigGas && g_cfg.engineRumble)
            engine = (t * (0.14f + 0.16f * t + 0.10f * in.revs) + 0.08f * g_cfg.engineIdle) * firing * g_cfg.engineRumbleScale;
        if (bigBrake && g_cfg.brakeGrind && b > 0) grind = (0.10f + (0.04f + 0.14f * b) * moving * out.grind);
        float ground = 0, land = 0;
        if (g_cfg.groundRumble) {   // with impulse triggers, only the wheel whose control is not on a trigger
            ground = 0.6f * std::min(1.0f, std::max(bigGas ? terrGas : 0.0f, bigBrake ? terrBrk : 0.0f));
            if (bigGas && bigBrake) land = out.landEnv * 0.6f;   // else the landing kick is in the triggers
        }
        heavy = std::max(heavy, std::min(1.0f, engine + grind + ground));
        heavy = std::max(heavy, std::min(1.0f, land));
    }
    // DualShock 4 / DualSense body motors, and an Xbox One / Series pad's grips (light = right, heavy = left).
    //  Gas:   light-motor buzz whose strength, beat rate and beat depth follow the revs, each beat a little
    //         different; the heavy motor surges while the engine pulls (revs climbing) and kicks once when the
    //         revs drop suddenly under throttle (gear change, bogging on a landing).
    //  Brake: a soft, slightly uneven drag on the heavy motor, firmer with the pull and with speed.
    //  Ground and landings: rear-wheel texture on the light motor, bumps and landings on the heavy one.
    // Revs come from the bike's own engine sound (see audio_hook: loops that rev, not ambience).
    float feelLight = 0, feelHeavy = 0;   // the riding feel alone (no game rumble), for the DualSense HD grip layer
    if (!bigKind && riding) {
        float dt = 0.004f;   // SDL thread tick
        float prevSlow = out.revsSlow;
        out.revsSlow += (in.revs - out.revsSlow) * 0.03f;
        float climb = (out.revsSlow - prevSlow) / dt;   // revs per second
        out.accEnv = std::max(out.accEnv * 0.985f, std::clamp(climb * 0.6f, 0.0f, 1.0f) * (t > 0 ? 1.0f : 0.0f));
        if (t > 0.4f && in.revs < out.revsSlow - 0.12f && out.shiftEnv < 0.2f) {   // sudden drop: gear change
            out.shiftEnv = 1.0f;
            out.cut = true; out.cutRevs = in.revs; out.cutAt = now;
        }
        out.shiftEnv *= 0.93f;   // ~60 ms kick
        // Engine feel cut, like a real bike (user, 2026-12-19): pulling the clutch or changing gear stops the
        // buzz for a moment; it comes back as soon as the revs climb again (or after 0.6 s).
        bool clutch = in.clutch > 0.3f;
        if (clutch && !out.clutchWas) { out.cut = true; out.cutRevs = in.revs; out.cutAt = now; }
        out.clutchWas = clutch;
        if (out.cut) {
            out.cutRevs = std::min(out.cutRevs, in.revs);
            if ((now - out.cutAt > 120 && in.revs > out.cutRevs + 0.04f) || now - out.cutAt > 600) out.cut = false;
        }
        const float cutK = out.cut ? 0.12f : 1.0f;
        if (out.phase < out.lastPhase) {   // new firing beat
            out.rng = out.rng * 1664525u + 1013904223u;
            out.beatAmp = 0.75f + 0.5f * ((out.rng >> 8) & 0xFFFF) / 65535.0f;
        }
        out.lastPhase = out.phase;

        if (twoMotor) {
            // Gas: the big motor thumps at low revs and leans in while the engine pulls; as the revs climb the small one's buzz
            // takes over, until the next gear. Nothing at idle (IdleBuzz is not for these), nor from brake or ground while standing.
            const float roll = in.terrainValid ? std::min(1.0f, in.speed / 5.0f) : 1.0f;
            float small = 0, big = 0;
            if (g_cfg.engineRumble) {
                FeelEngine(in, out, t, now, small, big);
                const float k = clutch ? 0.0f : std::min(g_cfg.engineRumbleScale / 0.4f, 2.0f);   // 0.4 = default
                small *= k;
                big *= k;
            }
            if (g_cfg.brakeGrind && b > 0) {
                big += (0.05f + 0.20f * b) * roll * (0.8f + 0.2f * std::min(out.grind, 1.6f));
                small += 0.16f * b * roll * out.grind;
            }
            if (g_cfg.groundRumble) {
                small += 0.35f * std::min(1.0f, terrGas) * roll;
                big += (0.30f * std::min(1.0f, std::max(out.bumpEnv[0], out.bumpEnv[1])) + 0.20f * b * terrBrk) * roll + 0.6f * out.landEnv;
            }
            light = std::max(light, Drive(small, 0.16f));
            heavy = std::max(heavy, Drive(big, 0.10f));
        }
        float buzz = 0, load = 0;
        if (g_cfg.engineRumble) {
            float k = g_cfg.engineRumbleScale;
            float depth = 0.55f - 0.30f * in.revs;   // low revs: distinct thumps; high revs: a tighter buzz
            float pulse = out.phase < 0.35f ? out.beatAmp : out.beatAmp * (1.0f - depth);
            buzz = (0.08f * g_cfg.engineIdle + t * (0.04f + 0.16f * in.revs)) * pulse * k * cutK;
            load = (t * (0.10f * out.accEnv) + 0.30f * out.shiftEnv) * k;
        }
        float drag = 0;
        if (g_cfg.brakeGrind && b > 0) {
            float soft = 0.85f + 0.15f * std::min(out.grind, 1.0f);   // grit without the hard bites
            drag = (0.05f + 0.11f * b) * moving * soft;
        }
        float tex = 0, thump = 0;
        if (g_cfg.groundRumble) {
            tex = 0.35f * std::min(1.0f, terrGas);
            thump = 0.30f * std::min(1.0f, std::max(out.bumpEnv[0], out.bumpEnv[1])) + 0.5f * out.landEnv + b * 0.25f * terrBrk;
        }
        const float kindK = xboxGrip ? 0.85f : 1.0f;   // the triggers carry the engine and brakes as well
        feelLight = std::min(buzz + tex, 1.0f) * kindK;
        feelHeavy = std::min(load + drag + thump, 1.0f) * kindK;
        if (!twoMotor) { light = std::max(light, feelLight); heavy = std::max(heavy, feelHeavy); }
    } else if (!bigKind) {
        out.accEnv = out.shiftEnv = 0;
        out.revsSlow = in.revs;
        out.cut = out.clutchWas = false;
    }
    // DualSense over Bluetooth: HD haptics (ds5_haptics.cpp) play the same feel as a waveform, plus the classic
    // grip rumble (played by the waveform as well: the actuators can't take both) and a handlebar shake that
    // follows the speed. While they run, the classic rumble stays off.
    if (kind == PadKind::DualSense && g_cfg.ds5HdHaptics) {
        Ds5HapticFeed f;
        if (riding) {
            if (g_cfg.engineRumble)
                f.engine = std::min(1.0f, (0.10f * g_cfg.engineIdle + t * (0.35f + 0.45f * in.revs) + 0.5f * t * out.accEnv) *
                                              g_cfg.engineRumbleScale * (out.cut ? 0.12f : 1.0f));
            f.revs = in.revs;
            f.gripLight = feelLight;
            f.gripHeavy = feelHeavy;
            if (in.terrainValid && !in.inAir && g_cfg.groundRumble) f.speed = std::min(1.0f, in.speed / 20.0f);
            if (g_cfg.groundRumble) {
                f.gasTex = std::min(1.0f, terrGas);
                f.brakeTex = std::min(1.0f, terrBrk);
                f.thump = std::min(1.0f, 0.5f * std::max(out.bumpEnv[0], out.bumpEnv[1]) + 0.8f * out.landEnv);
            }
            if (g_cfg.brakeGrind && b > 0) f.brakeTex = std::max(f.brakeTex, (0.15f + 0.35f * b) * moving * std::min(out.grind, 1.3f));
        }
        f.impactBig = gameHeavy;
        f.impactSmall = gameLight;
        Ds5HapticsFeed(f);
        out.ds5Fed = true;
        if (Ds5HapticsLive()) heavy = light = 0;
    }
    // Xbox with impulse triggers: the grips as a DualShock's (above), the engine and brakes in the triggers too (below).
    // Body rumble: the game drives the two motors separately (PS2 DualShock actuators 1 and 0).
    // Sent at most every 12 ms so Bluetooth isn't flooded (stopping is always sent at once).
    // DualShock 4: its motors are much stronger than the others' (user, 2026-12-19: too strong).
    // On the cable the same numbers feel weaker (user, 2026-12-27: "the dualshock on wired has weaker rumble ... same goes to dualshock 4").
    if (kind == PadKind::DualShock4) { const float k4 = in.wired ? 0.95f : 0.65f; heavy = std::min(heavy * k4, 1.0f); light = std::min(light * k4, 1.0f); }
    // A DualSense without the waveform (HD Haptics off, or its sound device in use): SDL halves the motors of older firmware
    if (kind == PadKind::DualSense && in.wired) { heavy = std::min(heavy * 1.6f, 1.0f); light = std::min(light * 1.6f, 1.0f); }
    // Switch Pro Controller: HD Rumble (joined Joy-Cons through out.hd; Switch 2 over USB: plain). The engine in the right grip, its tone rising with the revs, with the rear
    // wheel's ground over it; brake and front wheel in the left; landings and the game's own rumble in both.
    if (kind == PadKind::Switch && !g_cfg.switchHdRumble && out.switchOn && SendHd(pad, out, {}, {})) out.switchOn = false;
    // Steam Controllers get the same two sides through their own sink.
    if ((kind == PadKind::Switch ? g_cfg.switchHdRumble : out.hd != nullptr) && out.switchHd != HapticOutput::HdNo) {
        if (out.switchHd == HapticOutput::HdUnknown) {
            out.switchHd = SendHd(pad, out, {}, {}) || out.hd ? HapticOutput::HdYes : HapticOutput::HdNo;
            if (kind == PadKind::Switch) Log("Switch HD Rumble: %s", out.switchHd == HapticOutput::HdYes ? "yes" : "not on this controller / connection, plain rumble");
        }
        if (out.switchHd == HapticOutput::HdYes) {
            if (now - out.lastRumble < 30) return;   // SDL's own pace for these
            HdGrip l, r;
            l.lo.hz = 70; l.hi.hz = 210; r.hi.hz = 250;
            r.lo.hz = 55 + 110 * in.revs;
            if (riding && g_cfg.engineRumble) r.lo.amp = (0.10f * g_cfg.engineIdle + t * (0.22f + 0.28f * in.revs)) * firing * g_cfg.engineRumbleScale;
            if (riding && g_cfg.brakeGrind && b > 0) l.lo.amp = (0.10f + 0.28f * b) * moving * std::min(out.grind, 1.3f);
            float thump = gameHeavy;
            if (riding && g_cfg.groundRumble) {
                r.hi.amp = 0.7f * std::min(1.0f, terrGas);
                l.hi.amp = 0.7f * std::min(1.0f, terrBrk);
                thump = std::max(thump, 0.8f * out.landEnv);
            }
            for (HdGrip* g2 : {&l, &r}) {
                if (thump > g2->lo.amp) g2->lo = {60, thump};
                if (gameLight > g2->hi.amp) g2->hi = {170, gameLight};
                for (HdTone* tone : {&g2->lo, &g2->hi}) tone->amp = tone->amp < 0.02f ? 0 : std::min(tone->amp, 0.9f);
            }
            const bool on = l.lo.amp > 0 || l.hi.amp > 0 || r.lo.amp > 0 || r.hi.amp > 0;
            if (on || out.switchOn) {
                if (SendHd(pad, out, l, r)) out.switchOn = on;   // the stop is sent again if it didn't go out
                out.lastRumble = now;
            }
            return;
        }
    }
    Uint16 low = U16(heavy), high = U16(light);
    if (twoMotor) {
        low &= 0xFF00; high &= 0xFF00;   // all these pads get is 8 bits
        // every 10 s of riding: what the motors did, to check the feel against the log
        static float most[2][2], game; static double sum[2]; static int n; static Uint64 last;
        if (riding) {
            for (int m = 0; m < 2; ++m) { const float v = m ? light : heavy; most[t > 0][m] = std::max(most[t > 0][m], v); if (t > 0) sum[m] += v; }
            game = std::max({game, gameHeavy, gameLight});
            n += t > 0;
        }
        if (now - last > 10000) {
            if (last && (n || most[0][0] + most[0][1] > 0))
                Log("two motors: on the gas big %.0f%% (up to %.0f%%), small %.0f%% (up to %.0f%%); off the gas up to %.0f%% / %.0f%%; the game's own up to %.0f%%",
                    n ? 100 * sum[0] / n : 0.0, 100 * most[1][0], n ? 100 * sum[1] / n : 0.0, 100 * most[1][1], 100 * most[0][0], 100 * most[0][1], 100 * game);
            std::memset(most, 0, sizeof most); sum[0] = sum[1] = 0; game = 0; n = 0; last = now;
        }
    }
    const Uint64 pace = twoMotor ? 20 : 12;   // a 2.4 GHz receiver can't take much more than 50 changes a second
    bool changed = low != out.low || high != out.high;
    bool stopping = !low && !high && (out.low || out.high);
    if ((changed && (stopping || now - out.lastRumble >= pace)) || ((low || high) && now - out.lastRumble > 150)) {
        SendRumble(pad, out, low, high);
        out.low = low; out.high = high;
        out.lastRumble = now;
    }
    if (out.hid) out.hid->Pump();

    // Lightbar (DualShock 4 / DualSense); resent now and then in case another app changed it. Off = dark (the
    // settings menu switches it while playing, so the last colour mustn't stay lit).
    const unsigned led = in.lightbar ? in.ledColor : 0x000000u;
    if ((kind == PadKind::DualShock4 || kind == PadKind::DualSense) && (led != out.led || now - out.lastLed > 5000)) {
        SDL_SetGamepadLED(pad, (Uint8)(led >> 16), (Uint8)(led >> 8), (Uint8)led);
        if (kind == PadKind::DualShock4) SpeakerSetLightbar(led);
        if (led != out.led) Log(in.lightbar ? "lightbar %06X" : "lightbar off", led);
        out.led = led;
        out.lastLed = now;
    }

    if (kind == PadKind::Xbox && in.triggerMotors) {
        // Impulse triggers ([Xbox] switches):
        //  RT (gas):   engine buzz from the moment it is pressed in game: stronger with the pull and the revs,
        //              with a firing beat that speeds up with the revs; plus the ground under the rear wheel.
        //  LT (brake): grinding: rough, uneven texture with occasional bites, harder with the pull and speed;
        //              plus the ground under the front wheel.
        //  both:       landing / crash kicks, strongest on the trigger you're holding.
        // Impulse motors are barely felt below ~25 %, so a held trigger never drops under ~30 %.
        float s = g * g_cfg.triggerRumbleScale;
        float k = g_cfg.triggerRumbleScale / 0.6f;   // [Xbox] TriggerStrength, 0.6 = default
        float eng = riding && t > 0 ? (0.30f + 0.30f * t + 0.15f * in.revs) * firing * k : 0.0f;
        float brk = riding && b > 0 ? (0.28f + (0.10f + 0.32f * b) * moving * out.grind) * k : 0.0f;   // floor + grit
        if (!g_cfg.xboxEngineTriggers) eng = 0;                     // [Xbox] EngineOnTriggers
        if (!g_cfg.brakeGrind) brk = 0;                             // [Xbox] BrakeGrind
        if (!g_cfg.xboxTerrainTriggers) terrGas = terrBrk = 0;      // [Xbox] TerrainOnTriggers
        eng += t * terrGas * k;
        brk += b * terrBrk * k;
        float land = out.landEnv * 0.8f * k;
        if (!g_cfg.xboxLandingTriggers) { land = 0; s = 0; }        // [Xbox] LandingKicks
        float side[2] = {0, 0};
        if (in.gasTrigger >= 0) side[in.gasTrigger] = std::max({eng, land, s * (t > 0.1f ? 1.0f : 0.35f)});
        if (in.brakeTrigger >= 0) side[in.brakeTrigger] = std::max({side[in.brakeTrigger], brk, land, s * (b > 0.1f ? 1.0f : 0.35f)});
        if (in.gasTrigger < 0 && in.brakeTrigger < 0) side[0] = side[1] = s * 0.35f;
        side[0] = std::min(side[0], 1.0f);
        side[1] = std::min(side[1], 1.0f);
        {   // every 10 s: average trigger output while held, to check the feel against the log
            static double sum[2]; static int cnt; static Uint64 last;
            sum[0] += side[0]; sum[1] += side[1]; ++cnt;
            if (now - last > 10000) {
                if (last && (sum[0] + sum[1]) > 0)
                    Log("impulse triggers: avg L %.0f%% R %.0f%% (gas %s, revs %.2f)", 100 * sum[0] / cnt, 100 * sum[1] / cnt,
                        in.gasTrigger == 1 ? "R" : in.gasTrigger == 0 ? "L" : "-", in.revs);
                sum[0] = sum[1] = 0; cnt = 0; last = now;
            }
        }
        Uint16 tl = U16(side[0]), tr = U16(side[1]);
        bool trigChanged = tr != out.trigR || tl != out.trigL;
        if ((trigChanged && now - out.lastSend >= 12) || (!tl && !tr && (out.trigL || out.trigR)) ||
            ((tr || tl) && now - out.lastSend > 150)) {
            if (!SDL_RumbleGamepadTriggers(pad, tl, tr, 250)) {
                static int logged = 0;
                if (logged++ < 3) Log("impulse triggers: %s", SDL_GetError());
                tl = tr = 0;   // not sent: try again on the next change / refresh
            }
            out.trigR = tr; out.trigL = tl; out.lastSend = now;
        }
    }

    if (kind == PadKind::DualSense && g_cfg.adaptiveTriggers) {
        // Only in play (user 2026-12-19): paused, a menu over the game (results, options), the paddock, the main
        // menu and loading leave both triggers free. (Before, the throttle kept a light spring and the brake its
        // lever everywhere but the main menu.)
        const bool inPlay = riding && !GameMenuOpen() && !GameInPaddock();
        Uint8 eff[2][11];
        TriggerOff(eff[0]);
        TriggerOff(eff[1]);
        if (inPlay && in.gasTrigger >= 0) {
            Uint8* r = eff[in.gasTrigger];
            if (g > 0.2f) {
                // Impact / crash: the throttle trigger shakes with the hit.
                int amp = 4 + (int)(g * 4);
                int zones[10]; std::fill(zones, zones + 10, amp);
                ZoneEffect(r, 0x26, zones, (Uint8)(25 + g * 20));
            } else {
                // Riding (user, 2026-12-19): a resistance step in the first third of the pull, then past it the
                // throttle buzzes like a real bike's, stronger and faster with the revs and the pull (quantised
                // to limit traffic). The trigger can't resist and buzz at once, so it switches at the step
                // (with some overlap so it doesn't flicker). Clutch / gear change: the buzz stops until the revs
                // climb again (out.cut).
                if (t > 0.30f) out.r2Buzz = true;
                else if (t < 0.20f) out.r2Buzz = false;
                if (out.r2Buzz && !out.cut) {
                    // 1.6 (user, 2026-12-27: "strengthen the adaptive triggers ... a bit so the engine feel is more pronounced"): was
                    // 3 + 3 * revs + 2 * pull at 30..78 Hz. Low revs beat slower now, so single strokes are felt.
                    int amp = 5 + (int)(in.revs * 2.0f + t * 1.6f);
                    int zones[10]; std::fill(zones, zones + 10, amp);
                    ZoneEffect(r, 0x26, zones, (Uint8)(22 + 7 * (int)(in.revs * 8.0f)));
                } else {
                    const int step[10] = {0, 3, 6, 8, 8, 4, 4, 4, 5, 5};
                    ZoneEffect(r, 0x21, step);
                }
            }
        }
        if (inPlay && in.brakeTrigger >= 0 && in.brakeTrigger != in.gasTrigger) {
            // Brake: soft travel, then a firm lever near the end of the pull.
            const int brake[10] = {0, 1, 2, 2, 3, 5, 6, 8, 8, 8};
            ZoneEffect(eff[in.brakeTrigger], 0x21, brake);
        }
        SendDS5Triggers(pad, out, eff[1], eff[0], now);
    } else if (kind == PadKind::DualSense && out.ds5Sent) {
        // Adaptive triggers switched off while playing: release them (sent until the pad has the 'off' effect).
        Uint8 off[11];
        TriggerOff(off);
        if (std::memcmp(off, out.ds5TriggerR, 11) || std::memcmp(off, out.ds5TriggerL, 11))
            SendDS5Triggers(pad, out, off, off, now);
    }
}
void HapticsReset(SDL_Gamepad* pad, PadKind kind, HapticOutput& out) {
    out.landEnv = 0;
    out.bumpEnv[0] = out.bumpEnv[1] = 0;
    if (out.low || out.high) { SendRumble(pad, out, 0, 0); out.low = out.high = 0; }
    if (out.hid) out.hid->Pump();
    if (kind == PadKind::DualSense && out.ds5Fed) { out.ds5Fed = false; Ds5HapticsFeed({}); }   // another controller is played with now
    if (out.switchOn && SendHd(pad, out, {}, {})) out.switchOn = false;
    if (out.trigL || out.trigR) { SDL_RumbleGamepadTriggers(pad, 0, 0, 0); out.trigL = out.trigR = 0; }
    if (kind == PadKind::DualSense && out.ds5Sent) {
        Uint8 off[11];
        TriggerOff(off);
        if (std::memcmp(off, out.ds5TriggerR, 11) || std::memcmp(off, out.ds5TriggerL, 11)) {
            out.lastSend = 0;
            SendDS5Triggers(pad, out, off, off, SDL_GetTicks() + 1000);
        }
    }
}
