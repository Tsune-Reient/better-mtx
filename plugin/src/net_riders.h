#pragma once
#include <cstdint>

// Online and LAN games: the other players' bikes. The game runs no physics for them here, only moves them to where their owners say, and knows nothing of
// their wheels. See net_riders.cpp.
bool NetGame();                                 // a session with other PCs (the game's InNetGame)
bool NetMenuOpen();                             // in such a session, which never pauses: one of the game's menus is open over the ride
void NetRidersTick();                           // game thread, every frame: looks at the ground under them; ruts
unsigned char* NetBikeOf(const void* rider);    // what we know of such a bike, laid out as the game's own bikes are (only the parts we read); null: ridden here, or not known
