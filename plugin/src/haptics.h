#pragma once
#include <SDL3/SDL.h>

#include <memory>

#include "hid_rumble.h"
#include "pads.h"
#include "switch_hd.h"

// Inputs the haptics engine mixes from (filled by the SDL thread each tick).
struct HapticInputs {
    float rumbleBig = 0;    // game force feedback, heavy motor 0..1
    float rumbleSmall = 0;  // game force feedback, light motor 0..1
    float throttle = 0;     // gas 0..1 (whatever control carries it)
    float brake = 0;        // brake 0..1
    float clutch = 0;       // clutch 0..1
    int gasTrigger = -1;    // trigger carrying gas: 0 = left, 1 = right, -1 = none (button)
    int brakeTrigger = -1;
    float revs = 0;         // 0..1 engine revs
    bool onBike = false;    // engine running (riding)
    unsigned ledColor = 0;  // 0xRRGGBB lightbar
    bool wired = false;     // on the cable
    bool lightbar = true;   // lightbar enabled for this controller kind
    bool triggerMotors = false;   // Xbox One/Series impulse triggers available (and enabled)
    // Terrain (player 1's bike physics, see terrain.h). Wheel 0 = rear, 1 = front.
    bool terrainValid = false;
    float speed = 0;        // m/s, absolute
    bool inAir = false;
    float rough[2] = {};    // 0..1 surface roughness under each wheel (0 when not touching)
    float bump[2] = {};     // metres of suspension movement since the last update
    float slide[2] = {};    // m/s sideways slide
    float landing = 0;      // landing impact speed, m/s (0 = none this update)
};

// Per-controller output state, owned by the SDL thread.
struct HapticOutput {
    Uint16 low = 0, high = 0, trigL = 0, trigR = 0;
    std::shared_ptr<HidRumble> hid;   // controllers SDL has no rumble for: ours
    std::shared_ptr<HdSink> hd;       // Joy-Cons: HD Rumble without SDL; Steam Controllers (steam_haptics.h)
    enum { HdUnknown, HdYes, HdNo } switchHd = HdUnknown;   // Switch: does SDL take HD Rumble packets for it?
    bool switchOn = false;            // HD Rumble playing
    unsigned char ds5TriggerR[11]{}, ds5TriggerL[11]{};
    bool ds5Sent = false;
    bool ds5Fed = false;
    Uint64 lastSend = 0;
    Uint64 lastRumble = 0, lastLed = 0;
    unsigned led = 0xFFFFFFFF;
    float phase = 0;           // engine firing-pulse phase
    float bumpEnv[2] = {};     // decaying bump envelopes (rear, front)
    float landEnv = 0;         // decaying landing kick
    float noise = 1;           // surface texture jitter
    Uint64 noiseAt = 0;
    unsigned rng = 0x9E3779B9u;
    float grind = 1;           // brake grind texture (irregular, with occasional bites)
    Uint64 grindNext = 0;
    Uint64 lastPedal = 0;      // last time gas or brake was held (replays / CPU riding: no ground feel)
    // DualShock / DualSense engine feel
    float revsSlow = 0;        // smoothed revs (~150 ms), to see the engine pull or drop
    float accEnv = 0;          // revs climbing: load surge on the heavy motor
    float shiftEnv = 0;        // sudden rev drop under throttle (gear change / landing bog): short kick
    float beatAmp = 1;         // per-beat strength, re-rolled each firing beat so the buzz isn't uniform
    float lastPhase = 0;
    // Engine feel cut (clutch pulled, gear change) until the revs climb again
    bool cut = false, clutchWas = false;
    float cutRevs = 0;
    Uint64 cutAt = 0;
    // Two plain motors (Xbox 360, generic): an engine of their own (haptics.cpp, FeelEngine)
    struct Feel {
        Uint64 at = 0, shiftAt = 0;
        float rpm = 0, speed = 0, pull = 0;     // 0..1, m/s, m/s2 (smoothed)
        int gear = 0, shifts = 0;
        float phase = 0, beat[2] = {1, 1};      // the uneven beat, and how strong this one is for each motor
        float drift[2] = {}, driftTo[2] = {};   // slow wandering of each motor, -1..1
        Uint64 driftNext[2] = {};
    } feel;
    bool r2Buzz = false;      // DualSense R2 past its resistance step: buzzing
};

void HapticsUpdate(SDL_Gamepad* pad, PadKind kind, const HapticInputs& in, HapticOutput& out);
void HapticsReset(SDL_Gamepad* pad, PadKind kind, HapticOutput& out);
