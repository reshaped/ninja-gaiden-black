#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include "character/info.h"
#include "game/chapter.h"
#include "game/play.h"
#include "item/info.h"
#include "lighting/fog.h"
#include "lighting/effect_light.h"
#include "lighting/light_fade.h"
#include "lighting/light_group.h"
#include "lighting/lighting.h"
#include "lighting/node_light.h"
#include "map/frame.h"
#include "math/angle.h"
#include "math/float.h"
#include "math/matrix.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/model.h"
#include "shadow/volume.h"
#include "stage/dispatch.h"
#include "system/main.h"
#include "unit/unit.h"
#include "lighting/lighting/text.inc"
#include "lighting/lighting/values.inc"

// light_view_direction's default, as light_view_direction_set takes it
#define LIGHT_VIEW_TILT 0x4d00
#define LIGHT_VIEW_TURN 0xd000

void lighting_move_step(void);
void lights_flicker_step(void);
void units_light_group_update(void);
void light_fades_step(void);

// whether value appears in a list that ends with -1
//
// @hack link: __forceinline rather than inline keeps the search in line at the
// four calls in units_light_group_update
static __forceinline bool id_listed(const signed char *list, int value)
{
    for (; *list != -1; list++) {
        if (*list == value) {
            return true;
        }
    }
    return false;
}

// write the DirectionalLight direction for these angles to *to
static inline void light_direction_get(Vector *to, int tilt_angle,
                                       int turn_angle, float &cos_tilt)
{
    float turn = angle_radians(turn_angle - ANGLE_HALF_TURN);
    float tilt = angle_radians(tilt_angle);
    cos_tilt = cos(tilt);
    to->x = sin(turn) * cos_tilt;
    to->y = -sin(tilt);
    to->z = cos(turn) * cos_tilt;
}

int unread_42ca70 = UNREAD_WORD_INITIAL;

float shadow_volume_darkness = SHADOW_VOLUME_DARKNESS_INITIAL;

char *unread_game_root = GAME_ROOT_TEXT;
char *unread_extension = UNREAD_EXTENSION_TEXT;

unsigned short unit_light_rule_id[UNITS];

unsigned int light_unit_count;

short light_units[UNITS + 1];

int unread_8b50b0;

unsigned short unit_light_rule_key[UNITS];

unsigned int node_lights_kept_count;

int node_lights_kept_frame;

// the unit group that held each unit at its last update, or -1 for none.
// unit_light_group trails this value while the previous group fades out
char unit_light_group_found[UNITS];

char unit_light_group[UNITS];

// the linked list of the group in unit_light_group_found, or null
signed char *unit_light_group_found_linked[UNITS];

unsigned short *unit_light_rules[UNITS];

// chapter where light_view_direction last reset. each new chapter restores the
// default
unsigned char light_view_chapter;

// lighting.current as the last move began
LightingSet lighting_move_from;

LightFade light_fades[LIGHT_FADES];

unsigned char unit_light_group_unlinked[UNITS];

unsigned char unit_light_group_fade[UNITS];

// lighting.unit_current as the last move began
LightingSet lighting_move_from_unit;

unsigned char unit_light_group_state[UNITS];

EffectLight effect_lights[EFFECT_LIGHTS];

// @hack link: __forceinline in place of inline expands this call in both resets
static __forceinline void lighting_tables_reset(void)
{
    for (unsigned int i = 0; i < LIGHT_FADES; i++) {
        light_fades[i].sibling_index = -1;
    }
    for (unsigned int i = 0; i < EFFECT_LIGHTS; i++) {
        effect_lights[i].taken = 0;
    }
    memset(unit_light_group_found_linked, 0,
           sizeof(unit_light_group_found_linked));
    memset(unit_light_group_fade, 0, sizeof(unit_light_group_fade));
    memset(unit_light_group_unlinked, 0, sizeof(unit_light_group_unlinked));
    memset(unit_light_group, -1, sizeof(unit_light_group));
    memset(unit_light_group_found, -1, sizeof(unit_light_group_found));
    memset(unit_light_group_state, 0, sizeof(unit_light_group_state));
    fog_reset();
    unread_42ca70 = -1;
}

void lighting_start(void)
{
    LightingFile *file = lighting_file();
    if (file) {
        lighting.current = *file->sets;
        lighting.unit_current = *file->unit_sets;
        lighting.move_number = LIGHTING_NO_MOVE;
        lighting.reached = 0;
        lighting.move_steps = 0;
        lighting.move_left = 0;
        lighting.move_from_kept = 0;
        lighting.move_from_other_map = 0;
    }
    lighting_tables_reset();
    for (unsigned int i = 0; i < UNITS; i++) {
        unit_light_rule_id[i] = stage_id_count();
        unit_light_rules[i] = 0;
        unit_light_rule_key[i] = 0;
    }
    scene_lighting_loaded = 0;
    light_view_direction_set(LIGHT_VIEW_TILT, LIGHT_VIEW_TURN);
    node_lights_kept_count = 0;
    unread_8b50b0 = 0;
    light_view_chapter = chapter_current;
    node_lights_kept_frame = system_state.frame_count;
}

void lighting_reset(void)
{
    LightingFile *file = lighting_file();
    if (file) {
        lighting.current = *file->sets;
        lighting.unit_current = *file->unit_sets;
        lighting.move_number = LIGHTING_NO_MOVE;
        lighting.reached = 0;
        lighting.move_steps = 0;
        lighting.move_left = 0;
        lighting.move_from_kept = 0;
        lighting.file = file;
        lighting.move_file = file;
        lighting.move_from_other_map = 0;
    }
    lighting_tables_reset();
    shadow_volume_darkness = SHADOW_VOLUME_DARKNESS_RESET;
}

// @hack spelling: direction_turn only forwards to direction_transform, so its
// callers could call direction_transform directly
void direction_turn(float *to, const float *from, const Matrix *matrix)
{
    direction_transform(to, from, matrix);
}

void lighting_step(void)
{
    if (world_paused) {
        return;
    }
    light_unit_count = 0;
    short *listed = light_units;
    for (unsigned int i = 0; i < UNITS; i++) {
        if (units[i].light.on) {
            *listed++ = i;
            light_unit_count++;
        }
    }
    *listed = -1;
    lighting_move_step();
    light_fades_step();
    effect_lights_count_down();
    lights_flicker_step();
    units_light_group_update();
    unsigned char chapter = chapter_current;
    if (chapter != light_view_chapter) {
        light_view_direction_set(LIGHT_VIEW_TILT, LIGHT_VIEW_TURN);
    }
    light_view_chapter = chapter;
}

// blend directions in world space, then convert back to map space. a light
// enabled in only one set keeps its direction and fades by colour
void lighting_move_step(void)
{
    LightingFile *file = lighting_file();
    if (!file) {
        return;
    }
    if (lighting.move_number == LIGHTING_NO_MOVE) {
        lighting.file = file;
        return;
    }
    float to_share;
    float from_share;
    int number = lighting.move_number;
    int index = number & LIGHTING_SET_INDEX;
    if (lighting.move_steps) {
        from_share = (float)lighting.move_left / (float)lighting.move_steps;
        to_share = 1.0F - from_share;
    } else {
        from_share = 0.0F;
        to_share = 1.0F;
    }
    LightingSet *now = &lighting.current;
    LightingSet *to = number >= LIGHTING_SET_SECOND_HALF
                          ? &lighting.move_file->sets_second_half[index]
                          : &lighting.move_file->sets[index];
    LightingSet *from = &lighting_move_from;
    if (lighting.move_from_kept == 1) {
        from = &lighting.kept;
    }
    MapFrame *frame;
    float cos_tilt;
    for (unsigned int i = 0; i < LIGHTING_SET_LIGHTS; i++) {
        if (!from->lights[i].on && !to->lights[i].on) {
            // @bug logic: only light 0 blends ambient colour. with that light
            // off in both sets, ambient jumps at the end
            now->lights[i].on = 0;
        } else if (!from->lights[i].on) {
            now->lights[i].on = 1;
            now->lights[i].tilt = to->lights[i].tilt;
            now->lights[i].turn = to->lights[i].turn;
            if (i == 0) {
                now->ambient[0] =
                    to->ambient[0] * to_share + from->ambient[0] * from_share;
                now->ambient[1] =
                    to->ambient[1] * to_share + from->ambient[1] * from_share;
                now->ambient[2] =
                    to->ambient[2] * to_share + from->ambient[2] * from_share;
            }
            now->lights[i].color[0] = to->lights[i].color[0] * to_share;
            now->lights[i].color[1] = to->lights[i].color[1] * to_share;
            now->lights[i].color[2] = to->lights[i].color[2] * to_share;
        } else if (!to->lights[i].on) {
            now->lights[i].on = 1;
            now->lights[i].tilt = from->lights[i].tilt;
            now->lights[i].turn = from->lights[i].turn;
            if (i == 0) {
                now->ambient[0] =
                    to->ambient[0] * to_share + from->ambient[0] * from_share;
                now->ambient[1] =
                    to->ambient[1] * to_share + from->ambient[1] * from_share;
                now->ambient[2] =
                    to->ambient[2] * to_share + from->ambient[2] * from_share;
            }
            now->lights[i].color[0] = from->lights[i].color[0] * from_share;
            now->lights[i].color[1] = from->lights[i].color[1] * from_share;
            now->lights[i].color[2] = from->lights[i].color[2] * from_share;
        } else {
            now->lights[i].on = 1;
            Vector axis = {1.0F, 0.0F, 0.0F, 0.0F};
            Vector from_way;
            Vector to_way;
            Vector way;
            float tilt;
            float turn;
            light_direction_get(&from_way, from->lights[i].tilt,
                                from->lights[i].turn, cos_tilt);
            light_direction_get(&to_way, to->lights[i].tilt, to->lights[i].turn,
                                cos_tilt);
            int current_frame = map_frame_current;
            if (lighting.move_from_other_map) {
                direction_turn(&from_way.x, &from_way.x,
                               &map_frames[current_frame ^ 1].to_world);
                frame = &map_frames[current_frame];
                direction_turn(&to_way.x, &to_way.x, &frame->to_world);
            } else {
                frame = &map_frames[current_frame];
                direction_turn(&from_way.x, &from_way.x, &frame->to_world);
                direction_turn(&to_way.x, &to_way.x, &frame->to_world);
            }
            // @hack spelling: x adds the from_way product first, but it could
            // follow the y order and start with to_way
            vector_set_xyz(&way, from_way.x * from_share + to_way.x * to_share,
                           to_way.y * to_share + from_way.y * from_share,
                           to_way.z * to_share + from_way.z * from_share);
            direction_transform(&way.x, &way.x,
                                &map_frames[current_frame].from_world);
            vector_normalize(&way, &way);
            // vector_turn_and_tilt gives radians. its turn is a quarter turn
            // past a DirectionalLight's
            vector_turn_and_tilt(&axis, &way, &tilt, &turn);
            now->lights[i].tilt =
                angle_from_radians_unwrapped(tilt) & (ANGLE_TURN - 1);
            now->lights[i].turn =
                (angle_from_radians_unwrapped(turn) - ANGLE_TURN / 4) &
                (ANGLE_TURN - 1);
            if (i == 0) {
                now->ambient[0] =
                    to->ambient[0] * to_share + from->ambient[0] * from_share;
                now->ambient[1] =
                    to->ambient[1] * to_share + from->ambient[1] * from_share;
                now->ambient[2] =
                    to->ambient[2] * to_share + from->ambient[2] * from_share;
            }
            now->lights[i].color[0] = to->lights[i].color[0] * to_share +
                                      from->lights[i].color[0] * from_share;
            now->lights[i].color[1] = to->lights[i].color[1] * to_share +
                                      from->lights[i].color[1] * from_share;
            now->lights[i].color[2] = to->lights[i].color[2] * to_share +
                                      from->lights[i].color[2] * from_share;
        }
    }

    to = lighting.move_number >= LIGHTING_SET_SECOND_HALF
             ? &lighting.move_file->unit_sets_second_half[index]
             : &lighting.move_file->unit_sets[index];
    from = &lighting_move_from_unit;
    if (lighting.move_from_kept == 1) {
        from = &lighting.unit_kept;
    }
    now = &lighting.unit_current;
    // @hack spelling: store the on flag at a manual offset of 24 * i in all
    // four branches
    for (unsigned int i = 0; i < LIGHTING_SET_LIGHTS; i++) {
        if (!from->lights[i].on && !to->lights[i].on) {
            // @bug logic: as above, the ambient colour stays until the move
            // ends where light 0 is off in both sets
            ((DirectionalLight *)((unsigned char *)&now->lights +
                                  ((5 * i - (i << 1)) << 3)))
                ->on = 0;
        } else if (!from->lights[i].on) {
            ((DirectionalLight *)((unsigned char *)&now->lights +
                                  ((5 * i - (i << 1)) << 3)))
                ->on = 1;
            now->lights[i].tilt = to->lights[i].tilt;
            now->lights[i].turn = to->lights[i].turn;
            if (i == 0) {
                now->ambient[0] =
                    to->ambient[0] * to_share + from->ambient[0] * from_share;
                now->ambient[1] =
                    to->ambient[1] * to_share + from->ambient[1] * from_share;
                now->ambient[2] =
                    to->ambient[2] * to_share + from->ambient[2] * from_share;
            }
            now->lights[i].color[0] = to->lights[i].color[0] * to_share;
            now->lights[i].color[1] = to->lights[i].color[1] * to_share;
            now->lights[i].color[2] = to->lights[i].color[2] * to_share;
        } else if (!to->lights[i].on) {
            ((DirectionalLight *)((unsigned char *)&now->lights +
                                  ((5 * i - (i << 1)) << 3)))
                ->on = 1;
            now->lights[i].tilt = from->lights[i].tilt;
            now->lights[i].turn = from->lights[i].turn;
            if (i == 0) {
                now->ambient[0] =
                    to->ambient[0] * to_share + from->ambient[0] * from_share;
                now->ambient[1] =
                    to->ambient[1] * to_share + from->ambient[1] * from_share;
                now->ambient[2] =
                    to->ambient[2] * to_share + from->ambient[2] * from_share;
            }
            now->lights[i].color[0] = from->lights[i].color[0] * from_share;
            now->lights[i].color[1] = from->lights[i].color[1] * from_share;
            now->lights[i].color[2] = from->lights[i].color[2] * from_share;
        } else {
            ((DirectionalLight *)((unsigned char *)&now->lights +
                                  ((5 * i - (i << 1)) << 3)))
                ->on = 1;
            Vector axis = {1.0F, 0.0F, 0.0F, 0.0F};
            Vector from_way;
            Vector to_way;
            Vector way;
            float tilt;
            float turn;
            float from_cos_tilt;
            light_direction_get(&from_way, from->lights[i].tilt,
                                from->lights[i].turn, from_cos_tilt);
            light_direction_get(&to_way, to->lights[i].tilt, to->lights[i].turn,
                                cos_tilt);
            int current_frame = map_frame_current;
            if (lighting.move_from_other_map) {
                direction_turn(&from_way.x, &from_way.x,
                               &map_frames[current_frame ^ 1].to_world);
                frame = &map_frames[current_frame];
                direction_turn(&to_way.x, &to_way.x, &frame->to_world);
            } else {
                frame = &map_frames[current_frame];
                direction_turn(&from_way.x, &from_way.x, &frame->to_world);
                direction_turn(&to_way.x, &to_way.x, &frame->to_world);
            }
            vector_set_xyz(&way, to_way.x * to_share + from_way.x * from_share,
                           to_way.y * to_share + from_way.y * from_share,
                           to_way.z * to_share + from_way.z * from_share);
            direction_transform(&way.x, &way.x,
                                &map_frames[current_frame].from_world);
            vector_normalize(&way, &way);
            vector_turn_and_tilt(&axis, &way, &tilt, &turn);
            now->lights[i].tilt =
                angle_from_radians_unwrapped(tilt) & (ANGLE_TURN - 1);
            now->lights[i].turn =
                (angle_from_radians_unwrapped(turn) - ANGLE_TURN / 4) &
                (ANGLE_TURN - 1);
            if (i == 0) {
                now->ambient[0] =
                    to->ambient[0] * to_share + from->ambient[0] * from_share;
                now->ambient[1] =
                    to->ambient[1] * to_share + from->ambient[1] * from_share;
                now->ambient[2] =
                    to->ambient[2] * to_share + from->ambient[2] * from_share;
            }
            now->lights[i].color[0] = to->lights[i].color[0] * to_share +
                                      from->lights[i].color[0] * from_share;
            now->lights[i].color[1] = to->lights[i].color[1] * to_share +
                                      from->lights[i].color[1] * from_share;
            now->lights[i].color[2] = to->lights[i].color[2] * to_share +
                                      from->lights[i].color[2] * from_share;
        }
    }

    if (!lighting.move_left) {
        lighting.reached = lighting.move_number;
        lighting.file = lighting.move_file;
        lighting.current = lighting.move_file->sets[lighting.move_number];
        lighting.unit_current =
            lighting.move_file->unit_sets[lighting.move_number];
        lighting.move_number = LIGHTING_NO_MOVE;
        lighting.move_from_kept = 0;
    } else {
        lighting.move_left--;
    }
}

// shortest pulse duration and number of possible durations
#define FLICKER_SPAN_SHORTEST 20
#define FLICKER_SPAN_LENGTHS 10
// a waving light's depth is drawn from a range this wide about its level
#define FLICKER_SPREAD 0.05F

void lights_flicker_step(void)
{
    LightingFile *file = lighting_file();
    if (!file || !file->groups) {
        return;
    }
    // @bug logic: these walks never step a light's children, so a flicker
    // among them stays as its file gave it. with a span of 0 there, the
    // light's handler faults on a division by it
    for (LightGroup *group = file->groups; group->lights; group++) {
        for (GroupLight *entry = group->lights; entry->kind != LIGHT_END;
             entry++) {
            if (entry->kind == LIGHT_PULSING_POINT) {
                LightPoint *point = entry->point;
                if (!point->flicker.blinks) {
                    if (!point->flicker.left) {
                        point->flicker.left = point->flicker.span =
                            rand() % FLICKER_SPAN_LENGTHS +
                            FLICKER_SPAN_SHORTEST;
                        point->flicker.depth =
                            (rand() * (1.0F / 32768.0F) - 0.5F) *
                                FLICKER_SPREAD +
                            point->flicker.level;
                    } else {
                        point->flicker.left--;
                    }
                } else if (!point->flicker.left) {
                    // @hack spelling: truncate level with float_to_int here and
                    // a cast on the second pass
                    int whole = float_to_int(point->flicker.level);
                    float level = point->flicker.level;
                    float fraction = level - floor(level);
                    point->flicker.left = point->flicker.span =
                        (int)((fraction * (rand() * (1.0F / 32768.0F)) + 1.0F) *
                              whole);
                    // the handlers divide by span
                    if (!point->flicker.left) {
                        point->flicker.span = 1;
                    }
                    point->flicker.depth = 0.0F;
                    point->flicker.off = point->flicker.off == 0;
                } else {
                    point->flicker.left--;
                }
            } else if (entry->kind == LIGHT_FLICKERING_CONE) {
                LightFlickeringCone *cone = entry->flickering_cone;
                if (!cone->flicker.blinks) {
                    if (!cone->flicker.left) {
                        cone->flicker.left = cone->flicker.span =
                            rand() % FLICKER_SPAN_LENGTHS +
                            FLICKER_SPAN_SHORTEST;
                        cone->flicker.depth =
                            (rand() * (1.0F / 32768.0F) - 0.5F) *
                                FLICKER_SPREAD +
                            cone->flicker.level;
                    } else {
                        cone->flicker.left--;
                    }
                } else if (!cone->flicker.left) {
                    cone->flicker.left = cone->flicker.span =
                        (int)cone->flicker.level;
                    if (!cone->flicker.left) {
                        cone->flicker.span = 1;
                    }
                    cone->flicker.depth = 0.0F;
                    cone->flicker.off = cone->flicker.off == 0;
                } else {
                    cone->flicker.left--;
                }
            }
        }
    }
    if (!file->unit_groups) {
        return;
    }
    for (LightGroup *group = file->unit_groups; group->lights; group++) {
        for (GroupLight *entry = group->lights; entry->kind != LIGHT_END;
             entry++) {
            if (entry->kind == LIGHT_PULSING_POINT) {
                LightPoint *point = entry->point;
                if (!point->flicker.blinks) {
                    if (!point->flicker.left) {
                        point->flicker.left = point->flicker.span =
                            rand() % FLICKER_SPAN_LENGTHS +
                            FLICKER_SPAN_SHORTEST;
                        point->flicker.depth =
                            (rand() * (1.0F / 32768.0F) - 0.5F) *
                                FLICKER_SPREAD +
                            point->flicker.level;
                    } else {
                        point->flicker.left--;
                    }
                } else if (!point->flicker.left) {
                    float r = rand() * (1.0F / 32768.0F);
                    float level = point->flicker.level;
                    point->flicker.left = point->flicker.span =
                        (int)(((level - floor(level)) * r + 1.0F) *
                              (int)point->flicker.level);
                    if (!point->flicker.left) {
                        point->flicker.span = 1;
                    }
                    point->flicker.depth = 0.0F;
                    point->flicker.off = point->flicker.off == 0;
                } else {
                    point->flicker.left--;
                }
            } else if (entry->kind == LIGHT_FLICKERING_CONE) {
                LightFlickeringCone *cone = entry->flickering_cone;
                if (!cone->flicker.blinks) {
                    if (!cone->flicker.left) {
                        cone->flicker.left = cone->flicker.span =
                            rand() % FLICKER_SPAN_LENGTHS +
                            FLICKER_SPAN_SHORTEST;
                        cone->flicker.depth =
                            (rand() * (1.0F / 32768.0F) - 0.5F) *
                                FLICKER_SPREAD +
                            cone->flicker.level;
                    } else {
                        cone->flicker.left--;
                    }
                } else if (!cone->flicker.left) {
                    cone->flicker.left = cone->flicker.span =
                        (int)cone->flicker.level;
                    if (!cone->flicker.left) {
                        cone->flicker.span = 1;
                    }
                    cone->flicker.depth = 0.0F;
                    cone->flicker.off = cone->flicker.off == 0;
                } else {
                    cone->flicker.left--;
                }
            }
        }
    }
}

// select light groups at the character's focus part or the item's position
void units_light_group_update(void)
{
    LightingFile *file = lighting_file();
    if (!file) {
        return;
    }
    LightGroup *groups = file->unit_groups;
    if (groups) {
        int i;
        size_t cursor = (size_t)&units[0].record;
        memset(&i, 0, sizeof i);
        for (int left = UNITS; left; left--, i++, cursor += sizeof(Unit)) {
            struct UnitAndPosition {
                Unit *unit;
                const float *position;
            } pair;
            pair.position =
                ((Unit *)(cursor - offsetof(Unit, record)))->position;
            pair.unit = (Unit *)(cursor - offsetof(Unit, record));
            int take_found = 1;
            int in_use;
            const float *point;
            switch (pair.unit->family) {
            case UNIT_CHARACTER:
                in_use = character_infos[pair.unit->record].in_use;
                point = &pair.unit
                             ->points[model_tree_entry(pair.unit->model,
                                                       PART_TREE_FOCUS)
                                          ->children[0]]
                             .x;
                break;
            case UNIT_ITEM:
                in_use = item_infos[pair.unit->record].in_use;
                point = pair.position;
                break;
            default:
                continue;
            }
            if (!in_use) {
                continue;
            }
            int found = -1;
            LightGroup *group = groups;
            signed char *linked = 0;
            for (int group_index = 0; group->lights; group_index++, group++) {
                if (turned_bounds_contain(&group->bounds, point) &&
                    (!group->rooms ||
                     id_listed(group->rooms, pair.unit->room))) {
                    linked = group->linked;
                    found = group_index;
                    break;
                }
            }
            if (found != -1) {
                if (unit_light_group_state[i] == UNIT_LIGHT_GROUP_OUTSIDE) {
                    goto fade_in;
                } else if (unit_light_group_found[i] != found) {
                    // unit_light_group_found retains the group the unit just
                    // left
                    if (!linked) {
                        unit_light_group_state[i] = UNIT_LIGHT_GROUP_LEAVING;
                        unit_light_group_fade[i] = UNIT_LIGHT_GROUP_FADE_STEPS;
                    } else if (unit_light_group_found_linked[i] &&
                               id_listed(unit_light_group_found_linked[i],
                                         found)) {
                        if (!id_listed(linked, unit_light_group_found[i])) {
                        fade_in:
                            unit_light_group_state[i] =
                                UNIT_LIGHT_GROUP_ENTERING;
                            unit_light_group_fade[i] =
                                UNIT_LIGHT_GROUP_FADE_STEPS;
                        }
                    } else {
                        if (!id_listed(linked, unit_light_group_found[i])) {
                            unit_light_group_unlinked[i] = 1;
                        }
                        unit_light_group_state[i] = UNIT_LIGHT_GROUP_LEAVING;
                        unit_light_group_fade[i] = UNIT_LIGHT_GROUP_FADE_STEPS;
                    }
                }
            } else if (unit_light_group_state[i] != UNIT_LIGHT_GROUP_LEAVING &&
                       unit_light_group_state[i] != UNIT_LIGHT_GROUP_OUTSIDE) {
                unit_light_group_state[i] = UNIT_LIGHT_GROUP_LEAVING;
                unit_light_group_fade[i] = UNIT_LIGHT_GROUP_FADE_STEPS;
            }
            if (unit_light_group_state[i] == UNIT_LIGHT_GROUP_ENTERING) {
                if (unit_light_group_fade[i] > 0) {
                    unit_light_group_fade[i]--;
                } else {
                    unit_light_group_state[i] = found == -1
                                                    ? UNIT_LIGHT_GROUP_OUTSIDE
                                                    : UNIT_LIGHT_GROUP_INSIDE;
                    unit_light_group_unlinked[i] = 0;
                }
            } else if (unit_light_group_state[i] == UNIT_LIGHT_GROUP_LEAVING) {
                if (unit_light_group_fade[i] > 0) {
                    unit_light_group_fade[i]--;
                    take_found = 0;
                } else {
                    unit_light_group_state[i] = found == -1
                                                    ? UNIT_LIGHT_GROUP_OUTSIDE
                                                    : UNIT_LIGHT_GROUP_INSIDE;
                    unit_light_group_unlinked[i] = 0;
                }
            }
            unit_light_group_found[i] = (char)found;
            if (take_found) {
                unit_light_group[i] = (char)found;
            }
            unit_light_group_found_linked[i] = linked;
        }
    }
    // nothing reads where this search stops
    if (file->groups) {
        size_t cursor = (size_t)&units[0].family;
        for (unsigned int offset = 0; offset < sizeof(units);
             offset += sizeof(Unit), cursor += sizeof(Unit)) {
            if (*(unsigned char *)cursor == UNIT_OBJECT) {
                break;
            }
        }
    }
}

void light_fades_step(void)
{
    if (!lighting_file()) {
        return;
    }
    for (unsigned int i = 0; i < LIGHT_FADES; i++) {
        if (light_fades[i].sibling_index != -1) {
            LightFade *fade = &light_fades[i];
            light_fade_apply(fade);
            if (fade->left == 0) {
                fade->light->on = 0;
                fade->sibling->on = 1;
                fade->sibling_index = -1;
            } else {
                fade->left--;
            }
        }
    }
}

void lighting_move_start(int number, int steps)
{
    LightingFile *file = lighting_file();
    if (!file) {
        return;
    }
    if (lighting.move_number >= 0) {
        lighting.kept = lighting.current;
        lighting.unit_kept = lighting.unit_current;
        lighting.move_from_kept = 1;
    }
    // @bug logic: move_number is a short, so LIGHTING_SET_SECOND_HALF is
    // lost, and no move reaches the second halves. low bits of 0xffff stop
    // the move under way and start none. any other number with bit 15 set
    // makes the move read outside the sets
    lighting.move_number = number;
    lighting.move_left = steps;
    lighting.move_steps = steps;
    lighting.move_file = file;
    lighting.move_from_other_map = 0;
    lighting_move_from = lighting.current;
    lighting_move_from_unit = lighting.unit_current;
}

void lighting_move_start_from_other_map(int number, int steps)
{
    LightingFile *file = lighting_file();
    if (!file) {
        return;
    }
    if (lighting.move_number >= 0) {
        lighting.kept = lighting.current;
        lighting.unit_kept = lighting.unit_current;
        lighting.move_from_kept = 1;
    }
    // @bug logic: move_number is a short here too, as in lighting_move_start
    lighting.move_number = number;
    lighting.move_left = steps;
    lighting.move_steps = steps;
    lighting.move_file = file;
    lighting.move_from_other_map = 1;
    lighting_move_from = lighting.current;
    lighting_move_from_unit = lighting.unit_current;
}
