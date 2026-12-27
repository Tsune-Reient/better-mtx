#pragma once
#include <string>
#include <vector>

// Warning when a controller mapper is at work (mapper.cpp): DS4Windows, DSX, Steam Input...
struct MapperPads { bool steamInput = false, steamController = false; };   // what the connected controllers tell (pads.cpp)
// Names of what has taken over (or may take over) the controllers now; idle: programs that are open but not doing anything.
std::vector<std::string> MapperScan(const MapperPads& pads, std::vector<std::string>* idle = nullptr);
bool MapperBusHasPads(const wchar_t* service);        // a virtual controller bus with a controller plugged in right now
// A game controller is connected that another program has open for itself alone: nobody else gets its input. first: the
// device path of the first game controller, held or not (lock_test).
bool MapperPadHeld(std::wstring* first = nullptr);
std::string MapperHeldMessage(const std::vector<std::string>& names);   // names: the mappers that are open, if any
std::string MapperMessage(const std::vector<std::string>& names);
