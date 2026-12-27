#pragma once
#include <SDL3/SDL.h>

#include <cstdint>
#include <memory>

#include "switch_hd.h"

// Joy-Con 2 (Nintendo Switch 2), left + right as one controller, over Bluetooth LE ([Controls] JoyCon2=1, off by default).
// They aren't HID devices for Windows and SDL only has them over USB (with libusb), so this talks to them itself through Windows'
// own Bluetooth (WinRT, Windows 10 1703+) and shows them to SDL as a virtual controller: everything else works as with any pad.
// Not paired with Windows: hold the sync button on both after starting the game. Protocol: ndeadly/switch2_controller_research,
// TheFrano/joycon2cpp (MIT), SDL_hidapi_switch2.c.
void JoyCon2Start();                              // any thread; once
void JoyCon2Stop();                               // game over: motors off, connections closed (waits up to 1.5 s)
void JoyCon2Tick();                               // SDL thread: the virtual controller comes and goes with the pair
void JoyCon2Detach();                             // SDL thread, before SDL_Quit
bool JoyCon2IsOurs(SDL_JoystickID id);
std::shared_ptr<HdSink> JoyCon2Rumble();          // for that controller

// The formats, apart from Bluetooth (joycon2_test).
int JoyCon2Side(const uint8_t* maker, size_t n);  // Nintendo's advertisement data, after the maker id: 0 left, 1 right, -1 not one in sync mode
void JoyCon2Link(int side, bool on);
void JoyCon2Report(int side, const uint8_t* report, size_t n);   // input report 5
void JoyCon2Encode(const HdGrip& g, uint8_t counter, uint8_t out[42]);
bool JoyCon2Wanted(HdGrip out[2]);                // what the motors should do now; false: silent
