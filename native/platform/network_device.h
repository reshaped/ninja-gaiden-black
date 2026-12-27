#ifndef NGB_NETWORK_DEVICE_H
#define NGB_NETWORK_DEVICE_H

namespace ngb
{
// How often the game has ended a part of its online session since this was
// last asked. Ending all of it takes five calls.
unsigned take_network_calls();
} // namespace ngb

#endif
