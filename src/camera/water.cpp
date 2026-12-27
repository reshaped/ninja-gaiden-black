#include "camera/view.h"
#include "camera/water.h"
#include "game/play.h"
#include "lighting/fog.h"
#include "lighting/lighting.h"
#include "map/file.h"
#include "map/volume.h"
#include "scene/scene.h"
#include "sound/play.h"
#include "system/main.h"

// blend from * (1 - t) + toward * t. preserve the output alpha and mode
static inline void water_fog_blend(Fog *blended, const Fog *toward,
                                   const Fog *from, float t, float rest)
{
    blended->color[0] = toward->color[0] * t + from->color[0] * rest;
    blended->color[1] = toward->color[1] * t + from->color[1] * rest;
    blended->color[2] = toward->color[2] * t + from->color[2] * rest;
    blended->start = toward->start * t + from->start * rest;
    blended->end = toward->end * t + from->end * rest;
    blended->density = toward->density * t + from->density * rest;
}

int water_fogs_frame;
int water_fog_indices[2][WATER_FOGS];
int water_fogs_blending;
unsigned int water_fogs_blend_frame;
unsigned int water_fogs_blend_frames;
Fog water_fogs_from[WATER_FOGS];
Fog water_fogs_blended[WATER_FOGS];
int water_state_frame;
int water_state;
int water_sound_frame;
int water_reverb_above;
int water_lighting_frame;
int water_lighting_above;
int water_lighting_under;

int camera_water_state(void)
{
    if (world_paused) {
        return water_state;
    }
    if (system_state.frame_count == water_state_frame) {
        return water_state;
    }
    // CAMERA_WATER_NOW becomes CAMERA_WATER_BEFORE
    water_state = (water_state & CAMERA_WATER_NOW) << 1;
    if (volumes_kind_at(&camera.position.x, 0, 0, 0, 0) == VOLUME_WATER) {
        water_state |= CAMERA_WATER_NOW;
    }
    water_state_frame = system_state.frame_count;
    return water_state;
}

int camera_is_underwater(void)
{
    return (camera_water_state() & CAMERA_WATER_NOW) == CAMERA_WATER_NOW;
}

void camera_water_fogs_set(int length, int above_0, int above_1, int above_2,
                           int under_0, int under_1, int under_2)
{
    FogFile *file = (FogFile *)map_sections[MAP_SECTION_FOG];
    if (!file) {
        return;
    }
    int old; // the fog in force for the camera's side
    int *const &under_1_address = &under_1;
    switch (camera_water_state()) {
    case CAMERA_WATER_STAYED_ABOVE:
    case CAMERA_WATER_LEFT:
        old = water_fog_indices[WATER_ABOVE][WATER_FOG_ABOVE];
        if (above_0 != WATER_NONE && old != above_0) {
            fog_change_ask(above_0, length);
        }
        if (water_fogs_blending == 1) {
            water_fogs_from[WATER_FOG_ABOVE] =
                water_fogs_blended[WATER_FOG_ABOVE];
            water_fogs_from[WATER_FOG_UNDER] =
                water_fogs_blended[WATER_FOG_UNDER];
            water_fogs_from[WATER_FOG_SURFACE] =
                water_fogs_blended[WATER_FOG_SURFACE];
        } else {
            if (above_0 != WATER_NONE) {
                if (old != WATER_NONE) {
                    water_fogs_from[WATER_FOG_ABOVE] = file->fogs[old];
                    water_fogs_blended[WATER_FOG_ABOVE] = file->fogs[old];
                } else {
                    water_fogs_from[WATER_FOG_ABOVE] = file->fogs[above_0];
                    water_fogs_blended[WATER_FOG_ABOVE] = file->fogs[above_0];
                }
            }
            if (above_1 != WATER_NONE) {
                if (water_fog_indices[WATER_ABOVE][WATER_FOG_UNDER] !=
                    WATER_NONE) {
                    water_fogs_from[WATER_FOG_UNDER] =
                        file->fogs[water_fog_indices[WATER_ABOVE]
                                                    [WATER_FOG_UNDER]];
                    water_fogs_blended[WATER_FOG_UNDER] =
                        file->fogs[water_fog_indices[WATER_ABOVE]
                                                    [WATER_FOG_UNDER]];
                } else {
                    water_fogs_from[WATER_FOG_UNDER] = file->fogs[above_1];
                    water_fogs_blended[WATER_FOG_UNDER] = file->fogs[above_1];
                }
            }
            if (above_2 != WATER_NONE) {
                if (water_fog_indices[WATER_ABOVE][WATER_FOG_SURFACE] !=
                    WATER_NONE) {
                    water_fogs_from[WATER_FOG_SURFACE] =
                        file->fogs[water_fog_indices[WATER_ABOVE]
                                                    [WATER_FOG_SURFACE]];
                    water_fogs_blended[WATER_FOG_SURFACE] =
                        file->fogs[water_fog_indices[WATER_ABOVE]
                                                    [WATER_FOG_SURFACE]];
                } else {
                    water_fogs_from[WATER_FOG_SURFACE] = file->fogs[above_2];
                    water_fogs_blended[WATER_FOG_SURFACE] = file->fogs[above_2];
                }
            }
        }
        break;
    case CAMERA_WATER_ENTERED:
    case CAMERA_WATER_STAYED_UNDER:
        old = water_fog_indices[WATER_UNDER][WATER_FOG_UNDER];
        if (under_1 != WATER_NONE && old != under_1) {
            fog_change_ask(under_1, length);
        }
        if (water_fogs_blending == 1) {
            water_fogs_from[WATER_FOG_ABOVE] =
                water_fogs_blended[WATER_FOG_ABOVE];
            water_fogs_from[WATER_FOG_UNDER] =
                water_fogs_blended[WATER_FOG_UNDER];
            water_fogs_from[WATER_FOG_SURFACE] =
                water_fogs_blended[WATER_FOG_SURFACE];
        } else {
            if (under_0 != WATER_NONE) {
                if (water_fog_indices[WATER_UNDER][WATER_FOG_ABOVE] !=
                    WATER_NONE) {
                    water_fogs_from[WATER_FOG_ABOVE] =
                        file->fogs[water_fog_indices[WATER_UNDER]
                                                    [WATER_FOG_ABOVE]];
                    water_fogs_blended[WATER_FOG_ABOVE] =
                        file->fogs[water_fog_indices[WATER_UNDER]
                                                    [WATER_FOG_ABOVE]];
                } else {
                    water_fogs_from[WATER_FOG_ABOVE] = file->fogs[under_0];
                    water_fogs_blended[WATER_FOG_ABOVE] = file->fogs[under_0];
                }
                // @hack redundant: reload the unchanged underwater fog index
                old = water_fog_indices[WATER_UNDER][WATER_FOG_UNDER];
            }
            if (under_1 != WATER_NONE) {
                if (old != WATER_NONE) {
                    water_fogs_from[WATER_FOG_UNDER] = file->fogs[old];
                    water_fogs_blended[WATER_FOG_UNDER] = file->fogs[old];
                } else {
                    water_fogs_from[WATER_FOG_UNDER] = file->fogs[under_1];
                    water_fogs_blended[WATER_FOG_UNDER] = file->fogs[under_1];
                }
            }
            if (under_2 != WATER_NONE) {
                if (water_fog_indices[WATER_UNDER][WATER_FOG_SURFACE] !=
                    WATER_NONE) {
                    water_fogs_from[WATER_FOG_SURFACE] =
                        file->fogs[water_fog_indices[WATER_UNDER]
                                                    [WATER_FOG_SURFACE]];
                    water_fogs_blended[WATER_FOG_SURFACE] =
                        file->fogs[water_fog_indices[WATER_UNDER]
                                                    [WATER_FOG_SURFACE]];
                } else {
                    water_fogs_from[WATER_FOG_SURFACE] = file->fogs[under_2];
                    water_fogs_blended[WATER_FOG_SURFACE] = file->fogs[under_2];
                }
            }
        }
        break;
    }
    water_fog_indices[WATER_ABOVE][WATER_FOG_ABOVE] = above_0;
    water_fog_indices[WATER_ABOVE][WATER_FOG_UNDER] = above_1;
    water_fog_indices[WATER_ABOVE][WATER_FOG_SURFACE] = above_2;
    water_fog_indices[WATER_UNDER][WATER_FOG_ABOVE] = under_0;
    water_fog_indices[WATER_UNDER][WATER_FOG_UNDER] = *under_1_address;
    water_fog_indices[WATER_UNDER][WATER_FOG_SURFACE] = under_2;
    water_fogs_blend_frame = 0;
    water_fogs_blend_frames = length;
    water_fogs_blending = length != 0;
}

void camera_water_fogs_step(void)
{
    if (water_fogs_frame == system_state.frame_count) {
        return;
    }
    if (scene_current != SCENE_NONE) {
        return;
    }
    FogFile *file = (FogFile *)map_sections[MAP_SECTION_FOG];
    if (!file) {
        return;
    }
    int index;
    switch (camera_water_state()) {
    case CAMERA_WATER_ENTERED:
        index = water_fog_indices[WATER_UNDER][WATER_FOG_UNDER];
        if (index != WATER_NONE) {
            fog_change_ask(index, 0);
            water_fogs_blending = 0;
        }
        break;
    case CAMERA_WATER_LEFT:
        index = water_fog_indices[WATER_ABOVE][WATER_FOG_ABOVE];
        if (index != WATER_NONE) {
            fog_change_ask(index, 0);
            water_fogs_blending = 0;
        }
        break;
    }
    if (water_fogs_blending == 1) {
        if (!world_paused &&
            ++water_fogs_blend_frame >= water_fogs_blend_frames) {
            water_fogs_blending = 0;
        } else {
            float t =
                (float)water_fogs_blend_frame / (float)water_fogs_blend_frames;
            float rest = 1.0F - t;
            Fog *toward_above, *toward_under, *toward_surface;
            // @bug memory: a slot of WATER_NONE blends toward the 32 bytes
            // before the file's first fog. a camera_water_fogs_set that comes
            // meanwhile starts the slot's next blend from the mix
            switch (camera_water_state()) {
            case CAMERA_WATER_STAYED_ABOVE:
            case CAMERA_WATER_LEFT:
                toward_above = &file->fogs[water_fog_indices[WATER_ABOVE]
                                                            [WATER_FOG_ABOVE]];
                toward_under = &file->fogs[water_fog_indices[WATER_ABOVE]
                                                            [WATER_FOG_UNDER]];
                toward_surface =
                    &file->fogs[water_fog_indices[WATER_ABOVE]
                                                 [WATER_FOG_SURFACE]];
                break;
            case CAMERA_WATER_ENTERED:
            case CAMERA_WATER_STAYED_UNDER:
                toward_above = &file->fogs[water_fog_indices[WATER_UNDER]
                                                            [WATER_FOG_ABOVE]];
                toward_under = &file->fogs[water_fog_indices[WATER_UNDER]
                                                            [WATER_FOG_UNDER]];
                toward_surface =
                    &file->fogs[water_fog_indices[WATER_UNDER]
                                                 [WATER_FOG_SURFACE]];
                break;
            }
            water_fog_blend(&water_fogs_blended[WATER_FOG_ABOVE], toward_above,
                            &water_fogs_from[WATER_FOG_ABOVE], t, rest);
            water_fog_blend(&water_fogs_blended[WATER_FOG_UNDER], toward_under,
                            &water_fogs_from[WATER_FOG_UNDER], t, rest);
            water_fog_blend(&water_fogs_blended[WATER_FOG_SURFACE],
                            toward_surface, &water_fogs_from[WATER_FOG_SURFACE],
                            t, rest);
        }
    }
    water_fogs_frame = system_state.frame_count;
}

Fog *camera_water_fog(int slot)
{
    FogFile *file = (FogFile *)map_sections[MAP_SECTION_FOG];
    if (!file) {
        return 0;
    }
    Fog *fog = 0;
    int index;
    if (!(camera_water_state() & CAMERA_WATER_NOW)) {
        switch (slot) {
        case WATER_FOG_UNDER:
            index = water_fog_indices[WATER_ABOVE][WATER_FOG_UNDER];
            if (index != WATER_NONE) {
                if (!water_fogs_blending) {
                    fog = &file->fogs[index];
                } else {
                    fog = &water_fogs_blended[WATER_FOG_UNDER];
                }
            }
            break;
        case WATER_FOG_SURFACE:
            index = water_fog_indices[WATER_ABOVE][WATER_FOG_SURFACE];
            if (index != WATER_NONE) {
                if (!water_fogs_blending) {
                    fog = &file->fogs[index];
                } else {
                    fog = &water_fogs_blended[WATER_FOG_SURFACE];
                }
            }
            break;
        }
    } else {
        switch (slot) {
        case WATER_FOG_ABOVE:
            index = water_fog_indices[WATER_UNDER][WATER_FOG_ABOVE];
            if (index != WATER_NONE) {
                if (!water_fogs_blending) {
                    fog = &file->fogs[index];
                } else {
                    fog = &water_fogs_blended[WATER_FOG_ABOVE];
                }
            }
            break;
        case WATER_FOG_SURFACE:
            index = water_fog_indices[WATER_UNDER][WATER_FOG_SURFACE];
            if (index != WATER_NONE) {
                if (!water_fogs_blending) {
                    fog = &file->fogs[index];
                } else {
                    fog = &water_fogs_blended[WATER_FOG_SURFACE];
                }
            }
            break;
        }
    }
    return fog;
}

void camera_water_lighting_set(int steps, int above, int under)
{
    switch (camera_water_state()) {
    case CAMERA_WATER_STAYED_ABOVE:
    case CAMERA_WATER_LEFT:
        if (water_lighting_above != above && above != WATER_NONE) {
            lighting_move_start(above, steps);
        }
        break;
    case CAMERA_WATER_ENTERED:
    case CAMERA_WATER_STAYED_UNDER:
        if (water_lighting_under != under && under != WATER_NONE) {
            lighting_move_start(under, steps);
        }
        break;
    }
    water_lighting_above = above;
    water_lighting_under = under;
}

void camera_water_lighting_step(void)
{
    if (water_lighting_frame == system_state.frame_count) {
        return;
    }
    if (scene_current != SCENE_NONE) {
        return;
    }
    switch (camera_water_state()) {
    case CAMERA_WATER_ENTERED:
        if (water_lighting_under != WATER_NONE) {
            lighting_move_start(water_lighting_under, 0);
        }
        break;
    case CAMERA_WATER_LEFT:
        if (water_lighting_above != WATER_NONE) {
            lighting_move_start(water_lighting_above, 0);
        }
        break;
    }
    water_lighting_frame = system_state.frame_count;
}

void camera_water_sound_step(void)
{
    if (water_sound_frame == system_state.frame_count) {
        return;
    }
    switch (camera_water_state()) {
    case CAMERA_WATER_ENTERED:
        sound_reverb_set(WATER_REVERB_UNDER);
        channels_filtered = 1;
        channels_filter_set(1);
        break;
    case CAMERA_WATER_LEFT:
        sound_reverb_set(water_reverb_above);
        channels_filtered = 0;
        channels_filter_set(0);
        break;
    }
    water_sound_frame = system_state.frame_count;
}
