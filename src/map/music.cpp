// music follows the player through overlapping regions. keep the current track
// until the player leaves its region

#include "file/pointer_word.h"
#include "game/requests.h"
#include "map/file.h"
#include "map/frame.h"
#include "map/link.h"
#include "map/music.h"
#include "map/placement.h"
#include "math/angle.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "sound/channel.h"
#include "sound/play.h"
#include "stage/stage.h"
#include "unit/unit.h"

// fade in over three times the fade-out duration
#define MUSIC_REGION_FADE_FRAMES 30

void music_regions_step(void)
{
    unsigned char overriding_byte;
    unsigned char &overriding = overriding_byte;
    overriding = music_overriding;
    // @hack type: found holds the command word PLACEMENT_REGION_MUSIC
    int found = 0;
    unsigned char area = 0;
    unsigned char region = 0;
    int found_music = 0;
    unsigned char held_byte;
    unsigned char &held = held_byte;
    held = event_music_held;
    int *placement = (int *)map_sections[MAP_SECTION_PLACEMENTS];
    bool group_started = false;
    unsigned char found_area = MUSIC_AREA_NONE;
    unsigned char holding = 0; // last matching region
    bool still_in = false;
    held |= overriding;
    // the first group applies everywhere if it lists no regions
    unsigned char group_holds = 1;
    music_held = held;
    if (held == 1) {
        if (music_held_before != 1) {
            music_area = MUSIC_AREA_NONE;
            music_region = MUSIC_REGION_ASK;
        }
        return;
    }
    if (!music_up) {
        return;
    }
    Vector player = units[0].positions[0];
    matrix_push(&map_frames[map_frame_current].from_world);
    point_transform_inline(&player.x, &player.x, &matrix_current);
    matrix_pop(1);
    int start_test = *placement;
    placement += PLACEMENT_HEAD_WORDS;
    // @hack type: signed comparison of placement opcodes
    if (start_test >= (int)PLACEMENT_IN_CHAPTER &&
        start_test <= (int)PLACEMENT_TO_CHAPTER) {
        placement++;
    }
    placement += PLACEMENT_TAIL_WORDS;
    while (*placement != PLACEMENT_TEST_END) {
        int test = *placement++;
        unsigned short stage = (unsigned short)*placement++;
        int wanted = 1;
        area++;
        switch (test) {
        case PLACEMENT_IN_CHAPTER: {
            int chapter_word = *placement++;
            if (chapter_word != chapter) {
                wanted = 0;
            }
            break;
        }
        case PLACEMENT_FROM_CHAPTER: {
            int chapter_word = *placement++;
            if (chapter_word > chapter) {
                wanted = 0;
            }
            break;
        }
        case PLACEMENT_TO_CHAPTER: {
            int chapter_word = *placement++;
            if (chapter_word < chapter) {
                wanted = 0;
            }
            break;
        }
        }
        float area_x = *(float *)placement++;
        float area_y = *(float *)placement++;
        float area_z = *(float *)placement++;
        float area_size_x = *(float *)placement++;
        float area_size_y = *(float *)placement++;
        float area_size_z = *(float *)placement++;
        // @hack type: command holds a file offset until the area matches
        int *command = WORD_AS_POINTER(int *, *placement++);
        if (wanted && (stage == STAGE_ID_NONE || stage == units[0].stage) &&
            command) {
            bool beyond =
                area_x > player.x || player.x > area_x + area_size_x ||
                area_y > player.y || player.y > area_y + area_size_y ||
                area_z > player.z || player.z > area_z + area_size_z;
            if (beyond) {
                if (area == music_area) {
                    music_area = MUSIC_AREA_NONE;
                    music_region = MUSIC_REGION_ASK;
                }
            } else {
                command = (int *)(POINTER_AS_WORD(unsigned int, command) +
                                  map_file_base());
                while (*command != PLACEMENT_END) {
                    switch (*command++) {
                    case PLACEMENT_REGION: {
                        float x = *(float *)command++;
                        float y = *(float *)command++;
                        float z = *(float *)command++;
                        float size_x = *(float *)command++;
                        float size_y = *(float *)command++;
                        float size_z = *(float *)command++;
                        if (!group_started) {
                            group_started = true;
                            group_holds = 0;
                        }
                        region++;
                        Vector at;
                        vector_copy(&at, &player);
                        if (at.x >= x && size_x + x >= at.x && at.y >= y &&
                            size_y + y >= at.y && at.z >= z &&
                            size_z + z >= at.z) {
                            group_holds |= 1;
                            holding = region;
                            if (region == music_region) {
                                still_in = true;
                            }
                        }
                        break;
                    }
                    case PLACEMENT_TURNED_REGION: {
                        float x = *(float *)command++;
                        float y = *(float *)command++;
                        float z = *(float *)command++;
                        float size_x = *(float *)command++;
                        float size_y = *(float *)command++;
                        float size_z = *(float *)command++;
                        float angle_x = *(float *)command++;
                        float angle_y = *(float *)command++;
                        float angle_z = *(float *)command++;
                        if (!group_started) {
                            group_started = true;
                            group_holds = 0;
                        }
                        region++;
                        Vector offset;
                        point_set(&offset, player.x - x, player.y - y,
                                  player.z - z);
                        matrix_push_base();
                        matrix_rotate_y(angle_from_degrees(angle_y));
                        matrix_rotate_x(angle_from_degrees(angle_x));
                        matrix_rotate_z(angle_from_degrees(angle_z));
                        matrix_invert_rigid();
                        matrix_transform_direction(&matrix_current, &offset.x,
                                                   &offset.x);
                        matrix_pop(1);
                        if (offset.x >= 0.0F && size_x >= offset.x &&
                            offset.y >= 0.0F && size_y >= offset.y &&
                            offset.z >= 0.0F && size_z >= offset.z) {
                            group_holds |= 1;
                            holding = region;
                            if (region == music_region) {
                                still_in = true;
                            }
                        }
                        break;
                    }
                    case PLACEMENT_REGION_MUSIC: {
                        int music = *command++;
                        if (group_holds) {
                            found_music = music;
                            found = PLACEMENT_REGION_MUSIC;
                            found_area = area;
                        }
                        group_holds = 0;
                        group_started = false;
                        break;
                    }
                    }
                }
            }
        }
    }
    if (music_area == MUSIC_AREA_NONE && found_area != MUSIC_AREA_NONE) {
        // @bug logic: storing MUSIC_AREA_NONE instead of found_area resets the
        // region again next step. every other step requests the current track,
        // or every step if the track is found with no region holding the player
        music_area = MUSIC_AREA_NONE;
        music_region = MUSIC_REGION_ASK;
    }
    if (found != PLACEMENT_REGION_MUSIC) {
        if (holding != music_region) {
            music_fade(0, FADE_FROM_CURRENT, MUSIC_REGION_FADE_FRAMES);
            music_region = holding;
        }
    } else if (!still_in && holding != music_region) {
        music_play_fading_in(found_music, 100, MUSIC_REGION_FADE_FRAMES);
        music_region = holding;
    }
}
