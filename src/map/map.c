// compile as C to emit common symbols

#include "map/map.h"
#include "map/file.h"

unsigned char pad_notice_allowed_in_play;

unsigned short scene_pending;

unsigned short map_pending;

unsigned int *map_sections[MAP_SECTIONS];

unsigned short map_current;

unsigned char chapter;

unsigned char map_frame_current;

unsigned short camera_room_stage;
