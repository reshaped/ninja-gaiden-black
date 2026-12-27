// a music area groups regions by track. the player must be inside the area for
// its regions to count
#ifndef MAP_MUSIC_H
#define MAP_MUSIC_H

#define MUSIC_AREA_NONE 0xff
#define MUSIC_REGION_ASK 0xff

// always MUSIC_AREA_NONE, so the game keeps checking for a new area
extern unsigned char music_area;
// regions count from 1 across all matching areas. 0 means none. the game
// requests the current track again every other step, or every step if it plays
// with no region holding the player
extern unsigned char music_region;
extern unsigned char music_held; // 1 while a scene or an event has the music
extern unsigned char music_held_before; // music_held at the step before
extern unsigned char music_up; // 0 once an event has faded the music down
extern unsigned char event_music_held; // 1 while event_music is in force

// fade between regions unless a scene or event controls the music. recheck the
// region when control returns
void music_regions_step(void);

#endif
