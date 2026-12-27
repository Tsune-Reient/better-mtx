#pragma once
// Sony's controllers on the cable are sound devices of their own: the DualShock 4 a stereo one (its speaker), the DualSense one with
// four channels: 1 and 2 the speaker / headset, 3 and 4 the left and right grip's actuators. Shared with Windows' own mixer (WASAPI).
// Used by ds4_speaker.cpp and ds5_haptics.cpp when their controller isn't on Bluetooth (user 2026-12-27: "the dualshock on wired has weaker
// rumble and has no sound").
#include <windows.h>

#include <string>
#include <vector>

struct IAudioClient;
struct IAudioRenderClient;

enum class SonyPad { DualShock4 = 1, DualSense = 2 };

class UsbPad {
public:
    ~UsbPad() { Close(); }
    bool Open(SonyPad kind);             // the cable's sound device and, for the settings of its speaker, its HID interface
    void Close();
    bool IsOpen() const { return client_ != nullptr; }
    int Rate() const { return rate_; }
    int Channels() const { return channels_; }
    bool SpeakerFree() const { return speaker_; }   // no headset in the controller, and Windows doesn't play everything through it already
    int Room(int queuedMs);              // frames to write so that this much is waiting; -1: the device is gone (closed)
    bool Write(const float* frames, int n);   // interleaved, Channels() each
    float Gain() const { return gain_; }     // makes up for Windows' volume of the device (the grips hang on it as well)
    void Tick(int preGain, bool wantSpeaker);  // now and then: headset in or out, the speaker switched on / back

private:
    bool HidOpen();
    int HeadsetIn();                     // 1 / 0, -1 not known
    void SpeakerPath(bool on, int preGain);
    SonyPad kind_ = SonyPad::DualSense;
    IAudioClient* client_ = nullptr;
    IAudioRenderClient* render_ = nullptr;
    HANDLE hid_ = nullptr, ev_ = nullptr;
    unsigned short outLen_ = 0, inLen_ = 0;
    int rate_ = 0, channels_ = 0;
    unsigned buffer_ = 0;
    bool speaker_ = false, path_ = false, default_ = false;
    int gainSent_ = -1;
    float gain_ = 1;
    DWORD nextTick_ = 0;
    std::vector<unsigned char> buf_;
};

// 32 kHz mono (the speaker mix) to the device's rate, without a seam between blocks
struct SpeakerResampler {
    double pos = 0;
    float a = 0, b = 0;
    int Need(int n, int rate) const { return (int)(pos + (n - 1) * (32000.0 / rate)); }   // samples to hand over for n frames
    void Run(const float* in, float* out, int n, int rate) {
        const double step = 32000.0 / rate;
        for (int i = 0; i < n; ++i) {
            while (pos >= 1) { a = b; b = *in++; pos -= 1; }
            out[i] = a + (b - a) * (float)pos;
            pos += step;
        }
    }
};

// Which of the two takes the game's sounds: the one played with last (the other may hang on the cable to charge). None yet: both.
void SpeakerOwner(SonyPad kind);
bool SpeakerMine(SonyPad kind);
