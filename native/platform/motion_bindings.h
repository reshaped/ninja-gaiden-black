#pragma once

namespace ngb
{
// Both the standalone key-set file and section 0 of a motion pack have
// two levels of zero-terminated directories. Commands have one level.
void bind_motion(void *file, int bytes, bool packed);
void release_motion(void *file);
unsigned short ***motion_key_sets(void *file);
short *motion_command(void *file, unsigned int number);
} // namespace ngb
