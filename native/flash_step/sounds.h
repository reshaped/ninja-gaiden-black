#pragma once
#include "way.h"

// positional playback of the snap and whistle
namespace ngb::flash
{
// prepare the sound and join the mix once before play
void sounds_ready();
// Every step of play, before any of the rest. A menu holds the sounds, because
// it has no steps. A movie or a load ends them.
void sounds_step();
// He leaves from where he stands, for another place.
void sounds_leave(const Place &toward, int interval);
void sounds_stop();
} // namespace ngb::flash
