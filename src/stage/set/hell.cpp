// STG_HELL_01's event shadows, scene sparks and glows, sound and fog

#include <stddef.h>
#include "camera/view.h"
#include "effect/request.h"
#include "game/play.h"
#include "game/world.h"
#include "lighting/fog.h"
#include "lighting/lighting.h"
#include "map/ids.h"
#include "math/angle.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/rotate.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "object/object.h"
#include "particle/emit.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "scene/scene.h"
#include "screen/buffer.h"
#include "screen/shade.h"
#include "shadow/buffer.h"
#include "shadow/light.h"
#include "shadow/projector.h"
#include "shadow/receiver.h"
#include "shadow/volume.h"
#include "sound/play.h"
#include "stage/dispatch.h"
#include "stage/ids.h"
#include "stage/set/casters.h"
#include "stage/set/hell.h"
#include "unit/kinds.h"
#include "unit/unit.h"
#include "stage/set/hell/values.inc"

#define SHADOW_SETUPS 6
#define GLOWS 6
#define GLOWS_CLOCK 460 // the scene_clock the glows start at

struct CurveKey {
    float time; // in steps since GLOWS_CLOCK
    float value;
};
// a glow's own turn
struct GlowSpin {
    Vector turn; // about x, y and z, in radians
    float spin; // added to the turn about z for each step since GLOWS_CLOCK
    char pad_14[0xc];
};
// a unit a shadow is cast from, by its family and kind
struct ShadowCast {
    unsigned char family;
    char pad_1;
    unsigned short kind;
    int required; // nonzero where the shadow runs only with the unit found
    Unit *unit; // the unit hell_shadow_want found, or null
};
// meshes of a cast's model. the first node of each casts, if it has a matrix
struct ShadowTrack {
    ShadowCast *cast;
    int first_mesh;
    int meshes;
};
// casters, texture and light target for an event shadow
struct ShadowSetup {
    unsigned int cast_count;
    ShadowCast *casts;
    // the family and kind of the cast whose model's file holds the texture
    unsigned char texture_family;
    char pad_9;
    unsigned short texture_kind;
    int texture;
    unsigned int track_count;
    ShadowTrack *tracks;
    // the cast whose point the light stands SHADOW_EYE_DISTANCE back from
    ShadowCast *target;
    int target_point; // the part whose point that is
    ShadowProjector *projector;
};
// a glow, which turns to face the camera by its shares: 0 for none of the
// camera's angle, 1 for all of it
struct CameraGlow {
    short mesh; // of SOBJ_HE_REI's model
    float camera_x_share; // of the camera's tilt
    float camera_y_share; // of the camera's turn
    Vector position;
    Vector turn; // its own, about x, y and z, in radians
    float size;
    float alpha;
    char pad_38[8];
};
// the setup of the shadow cast while the event entry is selected
// (event_entry_selected, game/world.h)
struct EventShadowSetup {
    unsigned short entry;
    char pad_2[2];
    ShadowSetup setup;
};

void hell_shadow_step(void);
int hell_shadow_want(ShadowSetup *setup);
int hell_shadow_list(ShadowSetup *setup);
int hell_shadow_draw(ShadowSetup *setup);
void hell_s_kag_sparks_emit(void);
void hell_he_rei_glows_step(void);
void camera_glows_set(CameraGlow *glows, const Vector *point);
void camera_glows_queue(Model *model, CameraGlow *glows);
int hell_ayane_shadow_want(void);
int hell_ayane_shadow_list(void);
int hell_ayane_shadow_draw(void);

// the want callback assigns the active setup's texture to hell_shadow
ShadowProjector hell_shadow = {NULL,
                               HELL_SHADOW_IMAGE,
                               (ProjectorTest)hell_shadow_want,
                               (ProjectorTest)hell_shadow_list,
                               (ProjectorTest)hell_shadow_draw,
                               NULL};

// the casts and tracks of hell_shadow_setups, by the setup's index there. no
// setup uses the unread ones
ShadowCast hell_shadow_0_casts[2] = {
#include "stage/set/hell/hell_shadow_0_casts.inc"
};

ShadowTrack hell_shadow_0_tracks[2] = {
    {&hell_shadow_0_casts[0], HELL_SHADOW_0_TRACK_0_FIRST_MESH,
     HELL_SHADOW_0_TRACK_0_MESHES},
    {&hell_shadow_0_casts[1], HELL_SHADOW_0_TRACK_1_FIRST_MESH,
     HELL_SHADOW_0_TRACK_1_MESHES},
};

ShadowCast hell_shadow_1_casts[1] = {
#include "stage/set/hell/hell_shadow_1_casts.inc"
};

ShadowTrack hell_shadow_1_tracks[1] = {
    {&hell_shadow_1_casts[0], HELL_SHADOW_1_TRACK_FIRST_MESH,
     HELL_SHADOW_1_TRACK_MESHES},
};

ShadowCast hell_shadow_2_casts[1] = {
#include "stage/set/hell/hell_shadow_2_casts.inc"
};

ShadowTrack hell_shadow_2_tracks[1] = {
    {&hell_shadow_2_casts[0], HELL_SHADOW_2_TRACK_FIRST_MESH,
     HELL_SHADOW_2_TRACK_MESHES},
};

ShadowCast hell_shadow_3_casts[1] = {
#include "stage/set/hell/hell_shadow_3_casts.inc"
};

ShadowTrack hell_shadow_3_tracks[1] = {
    {&hell_shadow_3_casts[0], HELL_SHADOW_3_TRACK_FIRST_MESH,
     HELL_SHADOW_3_TRACK_MESHES},
};

ShadowCast hell_shadow_4_casts[1] = {
#include "stage/set/hell/hell_shadow_4_casts.inc"
};

ShadowTrack hell_shadow_4_tracks[1] = {
    {&hell_shadow_4_casts[0], HELL_SHADOW_4_TRACK_FIRST_MESH,
     HELL_SHADOW_4_TRACK_MESHES},
};

ShadowCast hell_shadow_unread_casts[3] = {
#include "stage/set/hell/hell_shadow_unread_casts.inc"
};

ShadowTrack hell_shadow_unread_tracks[3] = {
    {&hell_shadow_unread_casts[0], HELL_SHADOW_UNREAD_TRACK_0_FIRST_MESH,
     HELL_SHADOW_UNREAD_TRACK_0_MESHES},
    {&hell_shadow_unread_casts[1], HELL_SHADOW_UNREAD_TRACK_1_FIRST_MESH,
     HELL_SHADOW_UNREAD_TRACK_1_MESHES},
    {&hell_shadow_unread_casts[2], HELL_SHADOW_UNREAD_TRACK_2_FIRST_MESH,
     HELL_SHADOW_UNREAD_TRACK_2_MESHES},
};

ShadowCast hell_shadow_5_casts[1] = {
#include "stage/set/hell/hell_shadow_5_casts.inc"
};

ShadowTrack hell_shadow_5_tracks[1] = {
    {&hell_shadow_5_casts[0], HELL_SHADOW_5_TRACK_FIRST_MESH,
     HELL_SHADOW_5_TRACK_MESHES},
};

EventShadowSetup hell_shadow_setups[SHADOW_SETUPS] = {
#include "stage/set/hell/hell_shadow_setups.inc"
};

ShadowProjector hell_ayane_shadow = {NULL,
                                     HELL_AYANE_SHADOW_IMAGE,
                                     (ProjectorTest)hell_ayane_shadow_want,
                                     (ProjectorTest)hell_ayane_shadow_list,
                                     (ProjectorTest)hell_ayane_shadow_draw,
                                     NULL};

Vector unread_43d180[2] = {
#include "stage/set/hell/unread_43d180.inc"
};

#define DISTANCE_KEYS 5
#define ALPHA_KEYS 8
#define SIZE_KEYS 6
// how far each glow stands from its point toward the camera
CurveKey camera_glow_distance_curves[GLOWS][DISTANCE_KEYS] = {
#include "stage/set/hell/camera_glow_distance_curves.inc"
};

CurveKey camera_glow_alpha_curves[GLOWS][ALPHA_KEYS] = {
#include "stage/set/hell/camera_glow_alpha_curves.inc"
};

CurveKey camera_glow_size_curves[GLOWS][SIZE_KEYS] = {
#include "stage/set/hell/camera_glow_size_curves.inc"
};

GlowSpin camera_glow_spins[GLOWS] = {
#include "stage/set/hell/camera_glow_spins.inc"
};

// all glows share a random alpha multiplier each step
float camera_glow_alpha_scale_high = CAMERA_GLOW_ALPHA_SCALE_HIGH_INITIAL;
float camera_glow_alpha_scale_low = CAMERA_GLOW_ALPHA_SCALE_LOW_INITIAL;

unsigned short hell_shadow_rules[85] = {
#include "stage/set/hell/hell_shadow_rules.inc"
};

Unit *hell_ayane_shadow_unit; // Ayane's shadow caster

// the steps the world has run since hell_start
int hell_sound_steps = 0;

#define HELL_SHADE_PRESET 1
// repeat the sound every SOUND_PERIOD steps while SOUND_SIGNAL is set
#define SOUND_SIGNAL 0x18
#define REPEATED_SOUND (SOUND_BANK_MAP | MAP_LIVE_STORY_00 << 8)
#define SOUND_PERIOD 150
#define AYANE_SCENE_SIGNAL 0x1a // raised as SCENE_HELL_AYANE starts
// fog presets for SOBJ_HE_SW01 and SOBJ_HE_REI
#define SW01_FOG 2
#define REI_FOG 1

int hell_step(Stage *stage, StageMessage *message)
{
    if (scene_current != SCENE_HELL_AYANE) {
        screen_shade_set_preset(HELL_SHADE_PRESET, 0, 0, 0);
    }
    hell_shadow_step();
    if (!world_paused) {
        if (stage_signal_find(STG_HELL_01, SOUND_SIGNAL) &&
            hell_sound_steps % SOUND_PERIOD == 0) {
            bank_sound_start(REPEATED_SOUND, SOUND_NO_UNIT);
        }
        hell_sound_steps++;
    }
    if (scene_is_playing()) {
        switch (scene_current) {
        case SCENE_HELL_SPARKS:
            hell_s_kag_sparks_emit();
            break;
        case SCENE_HELL_GLOWS:
            hell_he_rei_glows_step();
            break;
        case SCENE_HELL_AYANE:
            if (scene_clock == 0) {
                stage_signal_raise(STG_HELL_01, AYANE_SCENE_SIGNAL);
            }
            break;
        }
    }
    Unit *unit = units;
    for (int i = UNITS; i; i--, unit++) {
        if (unit->family != UNIT_OBJECT) {
            continue;
        }
        switch (unit->kind) {
        case SOBJ_HE_SW01:
            for (int part = 0; part < UNIT_PARTS; part++) {
                if (unit->part_nodes[part]) {
                    stage_fog_queue(&unit->part_nodes[part]->states, SW01_FOG);
                }
            }
            break;
        case SOBJ_HE_REI:
            for (int part = 0; part < UNIT_PARTS; part++) {
                if (unit->part_nodes[part]) {
                    stage_fog_queue(&unit->part_nodes[part]->states, REI_FOG);
                }
            }
            break;
        }
    }
    return 1;
}

int hell_start(Stage *stage)
{
    hell_sound_steps = 0;
    stage_shadow_rules_set(stage, hell_shadow_rules, SHADOW_BUFFER_FOCUS);
    stage_shadow_rules_set(stage, hell_shadow_rules, SHADOW_BUFFER_CASTER);
    shadow_mode = SHADOW_MODE_IDLE;
    buffer_pass_on = 0;
    return 1;
}

int hell_end(Stage *stage)
{
    shadow_projector_end(&hell_ayane_shadow, NULL);
    stage_shadow_rules_set(stage, NULL, SHADOW_BUFFER_FOCUS);
    stage_shadow_rules_set(stage, NULL, SHADOW_BUFFER_CASTER);
    caster_pixel_level[0] = caster_pixel_level[1] = caster_pixel_level[2] =
        focus_pixel_floor = SHADOW_PIXEL_LEVEL_RESET;
    shadow_volume_darkness = SHADOW_VOLUME_DARKNESS_RESET;
    return 1;
}

// darker than the values restored by hell_end
#define HELL_PIXEL_LEVEL 0.8F
#define HELL_VOLUME_DARKNESS 0.6F

void hell_shadow_step(void)
{
    caster_pixel_level[0] = caster_pixel_level[1] = caster_pixel_level[2] =
        focus_pixel_floor = HELL_PIXEL_LEVEL;
    shadow_volume_darkness = HELL_VOLUME_DARKNESS;
    if (event_entry_selected != EVENT_ENTRY_NONE) {
        for (unsigned int i = 0; i < SHADOW_SETUPS; i++) {
            EventShadowSetup *entry = &hell_shadow_setups[i];
            if (event_entry_selected == entry->entry) {
                shadow_projector_step(&hell_shadow, &entry->setup);
                return;
            }
        }
    } else if (scene_current == SCENE_HELL_AYANE) {
        shadow_projector_step(&hell_ayane_shadow, NULL);
    } else {
        shadow_projector_end(&hell_shadow, NULL);
    }
}

// each unit can fill only the first matching cast. for each cast keep the
// last match with a model. all required casts must be filled to draw the shadow
int hell_shadow_want(ShadowSetup *setup)
{
    int result = PROJECTOR_START;
    for (unsigned int i = 0; i < setup->cast_count; i++) {
        setup->casts[i].unit = NULL;
    }
    for (unsigned int n = 0; n < UNITS; n++) {
        Unit *unit = &units[n];
        for (unsigned int i = 0; i < setup->cast_count; i++) {
            ShadowCast *cast = &setup->casts[i];
            if (unit->family == cast->family && unit->kind == cast->kind &&
                unit->model) {
                cast->unit = unit;
                if (unit->family == setup->texture_family &&
                    unit->kind == setup->texture_kind) {
                    setup->projector->model = unit->model->file;
                    setup->projector->texture = setup->texture;
                }
                break;
            }
        }
    }
    for (unsigned int i = 0; i < setup->cast_count; i++) {
        if (setup->casts[i].required && !setup->casts[i].unit) {
            result = 0;
            break;
        }
    }
    return result;
}

#define TRACKED_CASTERS 255 // can exceed SHADOW_CASTERS

int hell_shadow_list(ShadowSetup *setup)
{
    ShadowCaster casters[TRACKED_CASTERS + 1];
    ShadowCaster *at = casters;
    for (unsigned int i = 0; i < setup->track_count; i++) {
        ShadowTrack *track = &setup->tracks[i];
        Unit *unit = track->cast->unit;
        if (unit) {
            for (int k = 0; k < track->meshes; k++) {
                if (at - casters >= TRACKED_CASTERS) {
                    goto done;
                }
                unsigned int mesh = track->first_mesh + k;
                ModelNode *node = model_node_first(unit->model, mesh);
                if (node && node->matrix) {
                    at->model = unit->model;
                    // @hack redundant: at->node could reuse node, but
                    // model_node_first finds it a second time
                    at->node = model_node_first(unit->model, mesh);
                    at++;
                }
            }
        }
    }
done:
    at->model = NULL;
    at->node = NULL;
    shadow_receive_flags = SHADOW_RECEIVE_STAGES;
    shadow_casters_add(casters);
    return 1;
}

int hell_shadow_draw(ShadowSetup *setup)
{
    Unit *unit = setup->target->unit;
    if (!unit) {
        return 0;
    }
    Vector point;
    Vector eye;
    vector_copy3(&point, &unit->points[setup->target_point]);
    shadow_light_behind(&eye, &point, &shadow_direction, SHADOW_EYE_DISTANCE);
    shadow_light_store(&eye, &point);
    shadow_casters_update();
    return 1;
}

// the scene_clock of each emission: every multiple of SPARKS_PERIOD from
// SPARKS_FIRST through SPARKS_LAST, turned with the camera's roll, then
// SPARKS_LATE and the step after it, not turned
#define SPARKS_FIRST 20
#define SPARKS_LAST 55
#define SPARKS_PERIOD 12
#define SPARKS_LATE 120
#define SPARKS_ROLL_SCALE 6.0F

void hell_s_kag_sparks_emit(void)
{
    if (world_paused) {
        return;
    }
    if (!((scene_clock >= SPARKS_FIRST && scene_clock <= SPARKS_LAST &&
           scene_clock % SPARKS_PERIOD == 0) ||
          (scene_clock >= SPARKS_LATE && scene_clock <= SPARKS_LATE + 1))) {
        return;
    }
    Unit *unit = NULL;
    for (unsigned int i = 0; i < UNITS; i++) {
        if (units[i].family == UNIT_CHARACTER && units[i].kind == CHAR_S_KAG &&
            units[i].number == 0) {
            unit = &units[i];
            break;
        }
    }
    if (unit) {
        Vector point = {0.0F, 0.0F, 0.0F};
        // toward the world's -z. effect_swat_emit_turned sets the speed
        Vector direction = {0.0F, 0.0F, -0.3F};
        Vector turn = {0.0F, 0.0F, 0.0F};
        if (scene_clock <= SPARKS_LAST) {
            turn.x = camera.roll * SPARKS_ROLL_SCALE;
        }
        // @hack redundant: a copy could replace the add to a point of 0
        vector_add(&point, &point, &unit->points[0]);
        effect_swat_emit_turned(unit, &point, &direction, &turn.x);
    }
}

// the scene_clock at which SOBJ_HE_REI starts each move
#define HE_REI_MOVE_2_CLOCK 660
#define HE_REI_MOVE_4_CLOCK 780
#define HE_REI_MOVE_5_CLOCK 960
// the glows stand this far above SOBJ_HE_REI's part 0, and from its move 5 on
// at this part of CHAR_REI
#define HE_REI_GLOW_RISE 0.6F
#define REI_GLOW_PART 2
// the EFFECT_IMPACT of move 2: its variant, and the part it comes from
#define HE_REI_EFFECT_VARIANT 50
#define HE_REI_EFFECT_POINT 1

// start SOBJ_HE_REI's moves and queue the glows, which also need a CHAR_REI
void hell_he_rei_glows_step(void)
{
    Unit *he_rei = NULL;
    Unit *rei = NULL;
    for (unsigned int i = 0; i < UNITS; i++) {
        if (units[i].family == UNIT_OBJECT && units[i].kind == SOBJ_HE_REI) {
            he_rei = &units[i];
        }
        if (units[i].family == UNIT_CHARACTER && units[i].kind == CHAR_REI) {
            rei = &units[i];
        }
    }
    if (!world_paused && he_rei) {
        ObjectPlacement placement;
        placement.number = he_rei->number;
        placement.kind = SOBJ_HE_REI;
        if (scene_clock == HE_REI_MOVE_2_CLOCK) {
            short variant = HE_REI_EFFECT_VARIANT;
            effect_request(EFFECT_IMPACT, he_rei, &variant,
                           HE_REI_EFFECT_POINT);
            placement.move = 2;
            object_move_restart(&placement);
        } else if (scene_clock == HE_REI_MOVE_4_CLOCK) {
            placement.move = 4;
            object_move_restart(&placement);
        } else if (scene_clock == HE_REI_MOVE_5_CLOCK) {
            placement.move = 5;
            object_move_restart(&placement);
        }
    }
    if (scene_clock >= GLOWS_CLOCK && he_rei && rei) {
        Vector point;
        if (scene_clock < HE_REI_MOVE_5_CLOCK) {
            point.x = he_rei->position[0];
            point.y = he_rei->position[1];
            point.z = he_rei->position[2];
            vector_add(&point, &he_rei->points[0], &point);
            point.y += HE_REI_GLOW_RISE;
        } else {
            vector_copy3(&point, &rei->points[REI_GLOW_PART]);
        }
        CameraGlow glows[GLOWS] = {
            {0xd, 1.0F, 1.0F}, {0xb, 1.0F, 1.0F}, {0xc, 0.0F, 1.0F},
            {0xc, 0.0F, 1.0F}, {0xc, 0.0F, 1.0F}, {0xc, 0.0F, 1.0F},
        };
        camera_glows_set(glows, &point);
        camera_glows_queue(he_rei->model, glows);
    }
}

// the curve's value at t: linear between keys, and held past either end
static inline float curve_at(const CurveKey *keys, unsigned int count, float t)
{
    if (keys[0].time > t) {
        return keys[0].value;
    }
    float value = keys[count - 1].value;
    for (unsigned int k = 1; k < count; k++) {
        if (keys[k].time >= t) {
            // @bug arithmetic: two initial keys at t produce 0/0. at
            // GLOWS_CLOCK the last four glows have NaN distance, alpha and size
            value = (t - keys[k - 1].time) / (keys[k].time - keys[k - 1].time) *
                        (keys[k].value - keys[k - 1].value) +
                    keys[k - 1].value;
            break;
        }
    }
    return value;
}

// set each glow by its curves, at its distance from point toward the camera
void camera_glows_set(CameraGlow *glows, const Vector *point)
{
    unsigned int steps = scene_clock - GLOWS_CLOCK;
    float scale = (camera_glow_alpha_scale_high - camera_glow_alpha_scale_low) *
                      random_fraction() +
                  camera_glow_alpha_scale_low;
    Vector toward;
    vector_subtract(&toward, &camera.position, point);
    vector_normalize(&toward, &toward);
    for (unsigned int i = 0; i < GLOWS; i++) {
        float size =
            curve_at(camera_glow_size_curves[i], SIZE_KEYS, (float)steps);
        float alpha =
            curve_at(camera_glow_alpha_curves[i], ALPHA_KEYS, (float)steps);
        float distance = curve_at(camera_glow_distance_curves[i], DISTANCE_KEYS,
                                  (float)steps);
        vector_scale(&glows[i].position, &toward, distance);
        vector_add(&glows[i].position, &glows[i].position, point);
        glows[i].turn = camera_glow_spins[i].turn;
        glows[i].turn.z += ((float)steps * camera_glow_spins[i].spin);
        glows[i].size = size;
        glows[i].alpha = alpha * scale;
    }
}

void camera_glows_queue(Model *model, CameraGlow *glows)
{
    matrix_stack_push();
    for (int i = 0; i < GLOWS; i++) {
        CameraGlow *glow = &glows[i];
        matrix_load_base();
        matrix_rotate_y_radians(((short)camera.angle_y * ANGLE_TO_RADIANS) *
                                glow->camera_y_share);
        matrix_rotate_y_radians(glow->turn.y);
        matrix_rotate_x_radians_in(&matrix_current,
                                   -((short)camera.angle_x * ANGLE_TO_RADIANS) *
                                       glow->camera_x_share);
        matrix_rotate_x_radians(glow->turn.x);
        matrix_rotate_z_radians(glow->turn.z);
        matrix_scale(glow->size, glow->size, glow->size);
        matrix_move(&glow->position.x);
        mesh_queue(model, NULL, glow->mesh, &matrix_current, glow->alpha,
                   DRAW_GROUP_FRAME);
    }
    matrix_stack_pop();
}

// the last CHAR_AYANE with a model casts
int hell_ayane_shadow_want(void)
{
    int found = 0;
    for (unsigned int i = 0; i < UNITS; i++) {
        if (units[i].family == UNIT_CHARACTER && units[i].kind == CHAR_AYANE &&
            units[i].model) {
            found = PROJECTOR_START;
            hell_ayane_shadow_unit = &units[i];
            hell_ayane_shadow.model = hell_ayane_shadow_unit->model->file;
        }
    }
    return found;
}

// the first node of each mesh of the run casts, and must have a matrix
int hell_ayane_shadow_list(void)
{
    ShadowCaster casters[AYANE_MESHES + 1];
    Model *model = hell_ayane_shadow_unit->model;
    unsigned int i;
    for (i = 0; i < AYANE_MESHES; i++) {
        casters[i].model = model;
        casters[i].node = model_node_first(model, AYANE_FIRST_MESH + i);
    }
    casters[i].model = NULL;
    casters[i].node = NULL;
    caster_unit_filter = 0;
    shadow_receive_flags = SHADOW_RECEIVE_UNITS;
    shadow_casters_add(casters);
    return 1;
}

int hell_ayane_shadow_draw(void)
{
    Vector point;
    Vector eye;
    vector_copy3(&point, &hell_ayane_shadow_unit->points[0]);
    shadow_light_behind(&eye, &point, &light_view_direction,
                        SHADOW_EYE_DISTANCE);
    shadow_light_store(&eye, &point);
    shadow_casters_update();
    return 1;
}
