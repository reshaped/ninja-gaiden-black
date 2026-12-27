#pragma once
struct Vector;

// The places in the map that events asked about the player. Walking through one
// sets the event off, so Flash Step does not pass one by.
namespace ngb::flash
{
void area_near_point(const Vector &centre, float range_squared);
void area_in_box(const float (&box)[9]);
void area_in_volume(unsigned char volume);
void area_in_room(unsigned char room);
void area_on_line(const float (&line)[7]);

// The map's events have all asked. While he is away they see him without a
// move, and may stop asking about a place, so then keep the earlier ones too.
void areas_close(bool keep);
// How many there are, or -1 if there are more than can be kept, or if no event
// has run since the last areas_forget.
int areas_count();
void areas_forget();
// Whether he would be in one with his feet at a point of the world.
bool area_holds(int area, const Vector &feet);
// Whether the game would keep him on his stage there, in a room that is ready.
// The events of another stage ask nothing before he is on it, so its places are
// not known.
bool stage_keeps(const Vector &feet);
} // namespace ngb::flash
