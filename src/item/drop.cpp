// essence normally homes in on the player. charging pulls it straight to the
// weapon in slot 0

#include <d3d8types.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "camera/rig.h"
#include "camera/view.h"
#include "character/info.h"
#include "character/move.h"
#include "character/player.h"
#include "character/query.h"
#include "character/state.h"
#include "effect/effect.h"
#include "effect/request.h"
#include "effect/start.h"
#include "file/loaded.h"
#include "game/frame.h"
#include "game/pads.h"
#include "game/play.h"
#include "input/pad.h"
#include "item/drop.h"
#include "map/play.h"
#include "math/angle.h"
#include "math/curve.h"
#include "math/float_cast.h"
#include "math/float_step.h"
#include "math/float_word.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/material.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "particle/emit.h"
#include "render/distortion.h"
#include "render/draw_queue.h"
#include "render/graphics.h"
#include "render/mesh_pass.h"
#include "render/mesh_queue.h"
#include "render/pass_states.h"
#include "render/texture_animation.h"
#include "render/vertex_draw.h"
#include "screen/overlay.h"
#include "screen/ripple.h"
#include "screen/screen.h"
#include "sound/play.h"
#include "unit/kinds.h"
#include "unit/lookup.h"
#include "unit/unit.h"
#include "item/drop/values.inc"

// one ripple mesh per texture in LOADED_MODEL
#define DROP_RIPPLE_MESH_FIRST 9

// slowing and hovering drops can home within distance 4 of the player
#define DROP_HOMING_REACH_SQUARED 16.0F

// maximum delay between homing starts, in steps
#define DROPS_HOMING_DELAY_MOST 10

void drop_start(const Vector *point, const Vector *drift, unsigned short amount,
                unsigned char kind, unsigned char level);
void drop_steer(Vector *out, Drop *drop);
void drop_trail_queue(Drop *drop, float width, float alpha);
void drops_pull_start(void);
void drops_pull_cancel(void);
void drops_pull_end(void);
void drop_face(Drop *drop, const Vector *point);

// pickup radius squared
float drop_collect_reach_squared = DROP_COLLECT_REACH_SQUARED_INITIAL;

// squared camera distances. fade below the outer threshold and hide below the
// inner one
float drop_hide_distance_squared = DROP_HIDE_DISTANCE_SQUARED_INITIAL;
float drop_fade_distance_squared = DROP_FADE_DISTANCE_SQUARED_INITIAL;

// on a random step (one chance in drop_wander_period), nudge toward the target.
// below this squared distance, nudge in a random direction instead. restore
// drop_wander_speed after the nudge
float drop_wander_distance_squared = DROP_WANDER_DISTANCE_SQUARED_INITIAL;

// velocity multiplier per step while thrown or slowing
float drop_drift_damping = DROP_DRIFT_DAMPING_INITIAL;

float drop_wander_speed = DROP_WANDER_SPEED_INITIAL;

float drop_wander_push = DROP_WANDER_PUSH_INITIAL;

// vertical speed while hovering
float drop_rise = DROP_RISE_INITIAL;

unsigned short drop_wander_period = DROP_WANDER_PERIOD_INITIAL;

// pickup streak colors by kind, 0 to 255
Vector drop_collect_colors[DROP_KINDS] = {
#include "item/drop/drop_collect_colors.inc"
};

// head and body mesh indices in LOADED_MODEL. last entry unused
unsigned short drop_head_meshes[DROP_KINDS + 1] = {
#include "item/drop/drop_head_meshes.inc"
};
unsigned short drop_body_meshes[DROP_KINDS + 1] = {
#include "item/drop/drop_body_meshes.inc"
};

float drop_size_level3 = DROP_SIZE_LEVEL3_INITIAL;

float drop_size_level2 = DROP_SIZE_LEVEL2_INITIAL;

float drop_size_level1 = DROP_SIZE_LEVEL1_INITIAL;

float drop_size_level0 = DROP_SIZE_LEVEL0_INITIAL;

// trail colors by kind, 0 to 255
Vector drop_trail_colors[DROP_KINDS] = {
#include "item/drop/drop_trail_colors.inc"
};

// source mesh for each trail texture in LOADED_MODEL
unsigned short drop_trail_meshes[DROP_KINDS] = {
#include "item/drop/drop_trail_meshes.inc"
};

float drop_trail_width_level3 = DROP_TRAIL_WIDTH_LEVEL3_INITIAL;

float drop_trail_width_level2 = DROP_TRAIL_WIDTH_LEVEL2_INITIAL;

float drop_trail_width_level1 = DROP_TRAIL_WIDTH_LEVEL1_INITIAL;

float drop_trail_width_level0 = DROP_TRAIL_WIDTH_LEVEL0_INITIAL;

float unread_423028 = DROP_UNREAD_INITIAL;

// ripple fade starts at the smaller radius and ends at the larger one
float drop_ripple_distance_squared = DROP_RIPPLE_DISTANCE_SQUARED_INITIAL;
float drop_ripple_fade_distance_squared =
    DROP_RIPPLE_FADE_DISTANCE_SQUARED_INITIAL;

// ripple size relative to drop width
float drop_ripple_scale = DROP_RIPPLE_SCALE_INITIAL;

// one missing texture disables all ripples
int drop_ripples_ready = DROP_RIPPLES_READY_INITIAL;

struct DropLevels drop_levels[DROP_KINDS] = {
#include "item/drop/drop_levels.inc"
};

// remaining steps, -1 for idle. finish the pull on the step that sees 0
short drops_pull_steps;

int player_charge_filled;

struct Drop drops[DROPS];

// each drop that starts homing cuts the wait for the next one by a step. reset
// to DROPS_HOMING_DELAY_MOST when no drops remain in range
short drops_homing_delay;

int drops_pulling;

// steps until another drop can start homing
short drops_homing_wait;

void drops_and_ripples_reset(void)
{
    Model *model = (Model *)loaded_files[LOADED_MODEL].data;
    memset(drops, 0, sizeof(drops));
    drop_ripples_ready = 1;
    for (int i = 0; i < RIPPLE_TEXTURES; i++) {
        Mesh *mesh = model_mesh(model, DROP_RIPPLE_MESH_FIRST + i);
        TextureStage *stage = material_stage_inline(mesh->parts[0].material, 0);
        D3DTexture *texture = ripple_textures[i];
        stage->texture = texture;
        if (!texture) {
            drop_ripples_ready = 0;
            break;
        }
    }
    drops_reset();
}

void drops_reset(void)
{
    int i;
    Drop *drop;
    for (i = 0, drop = drops; i < DROPS; i++, drop++) {
        drop->head = 0;
        drop->body = 0;
        drop_clear(drop);
    }
    drops_homing_wait = 0;
    drops_pulling = 0;
    player_charge_filled = 0;
    drops_pull_steps = -1;
    drops_homing_delay = DROPS_HOMING_DELAY_MOST;
}

void drops_clear(void)
{
    int i;
    Drop *drop;
    for (i = 0, drop = drops; i < DROPS; i++, drop++) {
        drop_clear(drop);
    }
}

void drops_collect_all(void)
{
    int i;
    Drop *drop;
    for (i = 0, drop = drops; i < DROPS; i++, drop++) {
        if (drop->state) {
            player_pickup_add(drop->amount, drop->kind);
        }
        drop_clear(drop);
    }
}

// unused head mesh for a free slot
#define DROP_FREE_HEAD_MESH 2

void drop_clear(Drop *drop)
{
    Model *model = (Model *)loaded_files[LOADED_MODEL].data;
    drop->kind = 0;
    drop->amount = 0;
    drop->state = DROP_FREE;
    drop->age = 0;
    drop->steps = 0;
    drop->body_opacity = 0.0F;
    drop->opacity = 0.0F;
    drop->growth = 0.0F;
    drop->head_mesh = DROP_FREE_HEAD_MESH;
    drop->unk_38c = 0;
    if (drop->head) {
        node_remove(&model->nodes, drop->head);
    }
    if (drop->body) {
        node_remove(&model->nodes, drop->body);
    }
    drop->head = 0;
    drop->body = 0;
}

// minimum launch angle above horizontal
#define DROP_THROW_CLIMB (TURN_RADIANS / 16)
#define DROP_STEEP_THROW_CLIMB (TURN_RADIANS / 6)

void drop_scatter(const Vector *point, unsigned short amount,
                  unsigned char kind, unsigned char steep)
{
    if (amount > 0 && kind < DROP_KINDS) {
        Vector drift;
        if (steep != 1) {
            vector_random_cone(&drift, &axis_y, 1.0F, DROP_THROW_CLIMB);
            float speed = RANDOM_FRACTION() * 0.4F + 1.0F;
            vector_set_length(&drift, &drift, speed);
        } else {
            vector_random_cone(&drift, &axis_y, 1.0F, DROP_STEEP_THROW_CLIMB);
            float speed = (RANDOM_FRACTION() * 2.0F + 1.0F) * 0.9F;
            vector_set_length(&drift, &drift, speed);
        }
        DropLevels *levels = &drop_levels[kind];
        unsigned char level;
        if (amount >= levels->level_2_from) {
            level = 2;
        } else if (amount >= levels->level_1_from) {
            level = 1;
        } else {
            level = 0;
        }
        drop_start(point, &drift, amount, kind, level);
    }
}

// take a free slot if available. drift is in units per second. levels run from
// 0 to 3 but drop_scatter never requests 3
void drop_start(const Vector *point, const Vector *drift, unsigned short amount,
                unsigned char kind, unsigned char level)
{
    Model *model = (Model *)loaded_files[LOADED_MODEL].data;
    int i;
    Drop *drop;
    for (i = 0, drop = drops; i < DROPS; i++, drop++) {
        if (drop->state) {
            continue;
        }
        floats3_copy(&drop->position.x, &point->x);
        vector_scale(&drop->velocity, drift, 1.0F / SIXTIETHS_IN_STEPS(60));
        for (int k = 0; k < DROP_PAST_POINTS; k++) {
            floats3_copy(&drop->past[k].x, &point->x);
        }
        drop->age = 0;
        drop->steps = 0;
        drop->kind = kind;
        drop->amount = amount;
        drop->state = DROP_THROWN;
        drop->body_opacity = 0.0F;
        drop->opacity = 0.0F;
        drop->growth = 0.0F;
        drop->head_mesh = drop_head_meshes[kind];
        drop->roll = random_fraction() * TURN_RADIANS;
        drop->unk_38c = rand() % 30;
        drop->head =
            node_add(model->file, &model->nodes, drop_head_meshes[drop->kind]);
        drop->body =
            node_add(model->file, &model->nodes, drop_body_meshes[drop->kind]);
        // levels 0 through 3 select matched head and trail sizes.
        // points drops use level 1 at every valid level
        switch (level) {
        case 3:
            drop->size = drop_size_level3;
            drop->trail_width = drop_trail_width_level3;
            break;
        case 2:
            drop->size = drop_size_level2;
            drop->trail_width = drop_trail_width_level2;
            break;
        case 1:
            drop->size = drop_size_level1;
            drop->trail_width = drop_trail_width_level1;
            break;
        case 0:
            drop->size = drop_size_level0;
            drop->trail_width = drop_trail_width_level0;
            break;
        default:
            drop_clear(drop);
            return;
        }
        if (drop->kind == DROP_POINTS) {
            drop->size = drop_size_level1;
            drop->trail_width = drop_trail_width_level1;
        }
        return;
    }
}

// radius squared for the final approach
#define DROP_CLOSING_REACH_SQUARED 4.0F

// pickup effects
#define DROP_COLLECT_SOUND 0x90
#define DROP_COLLECT_SHAKE 26
#define DROP_COLLECT_STREAKS 14
#define DROP_COLLECT_LIGHT EFFECT_LIGHT_PRESET_PALE_BLUE
#define DROP_COLLECT_LIGHT_STEPS 15
#define DROP_COLLECT_OVERLAY_ALPHA 0xf0
#define DROP_COLLECT_OVERLAY_FADE 10 // in steps

void drop_collect(Drop *drop)
{
    Unit *player = &units[0];
    Unit *carried = unit_carried_item(player, 0);
    if (player->family == UNIT_CHARACTER && player->record < CHARACTERS) {
        CharacterInfo *info = &character_infos[player->record];
        if (info->in_use && (info->health_total <= 0 || player_revive_steps)) {
            return;
        }
    }
    Vector at;
    float distance_squared;
    if (drop->state != DROP_PULLED) {
        vector_copy3(&at, &player->points[0]);
        distance_squared = vector_distance_squared(&at, &drop->position);
        if ((drop->state == DROP_HOVERING || drop->state == DROP_SLOWING) &&
            distance_squared < DROP_HOMING_REACH_SQUARED &&
            player->move_subclass == MOVE_SUBCLASS_DEFAULT &&
            !pad_action_held(PAD_ACTION_GUARD) &&
            !pad_action_held(PAD_ACTION_SPECIAL_ATTACK) && !drops_homing_wait) {
            drop->state = DROP_HOMING;
            drop_face(drop, &player->points[0]);
            drops_homing_wait = drops_homing_delay;
            int i;
            Drop *other = drops;
            for (i = 0; i < DROPS; i++, other++) {
                if (other == drop || !other->state) {
                    continue;
                }
                if (vector_distance_squared(&at, &other->position) >
                    DROP_HOMING_REACH_SQUARED) {
                    continue;
                }
                if (drops_homing_delay > 0) {
                    --drops_homing_delay;
                }
                break;
            }
            if (i == DROPS) {
                drops_homing_delay = DROPS_HOMING_DELAY_MOST;
            }
        }
        if (drop->state == DROP_HOMING &&
            distance_squared < DROP_CLOSING_REACH_SQUARED) {
            drop->state = DROP_CLOSING;
            drop->age = 0;
            drop->steps = 0;
        }
    } else {
        // never runs. drops_step passes no pulled drop
        vector_copy3(&at, &carried->positions[0]);
        distance_squared = vector_distance_squared(&at, &drop->position);
    }
    // @hack spelling: the negated comparison also returns for NaN
    if (drop->state != DROP_CLOSING ||
        !(drop_collect_reach_squared > distance_squared)) {
        return;
    }
    player_pickup_add(drop->amount, drop->kind);
    effect_sound(0, DROP_COLLECT_SOUND, &player->points[0], SOUND_NO_UNIT, 0);
    EffectLightStart light;
    light.preset = DROP_COLLECT_LIGHT;
    light.group = 1;
    light.priority = 0;
    light.unk_0 = 0;
    light.steps = DROP_COLLECT_LIGHT_STEPS;
    effect_start_at(EFFECT_POINT_LIGHT, &at.x, &light, 0, 0);
    if (player->family == UNIT_CHARACTER && player->record < CHARACTERS &&
        character_states[player->record].enabled) {
        if (!(screen_flags & SCREEN_OVERLAID)) {
            EffectOverlayOnUnitRequest overlay = {1, 1.2F};
            effect_request(EFFECT_OVERLAY_ON_UNIT, player, &overlay, 1);
            screen_overlay.alpha = DROP_COLLECT_OVERLAY_ALPHA;
            screen_overlay_fade_out(DROP_COLLECT_OVERLAY_FADE);
        }
        camera_rig_shake_at(camera_system.current, DROP_COLLECT_SHAKE,
                            player->position);
        effect_streaks_emit(player, DROP_COLLECT_STREAKS, 0, &player->points[1],
                            &drop_collect_colors[drop->kind]);
        effect_request(EFFECT_DROP_COLLECT, player, &drop->kind, 1);
    }
    drop_clear(drop);
}

// a pulled drop must reach the weapon on the last step of the pull
void drop_move(Drop *drop)
{
    Vector move;
    Unit *carried = unit_carried_item(&units[0], 0);
    switch (drop->state) {
    case DROP_THROWN:
    case DROP_SLOWING:
        vector_copy3(&move, &drop->velocity);
        vector_scale(&drop->velocity, &drop->velocity, drop_drift_damping);
        break;
    case DROP_HOVERING:
    case DROP_FADING:
        // drop_advance can switch a homing, closing or pulled drop back to
        // hovering when the player goes down
        if (rand() % drop_wander_period == 0) {
            if (vector_distance_squared(&drop->position, &drop->target) <
                drop_wander_distance_squared) {
                vector_random_sphere(&move, 1.0F);
                vector_set_length(&move, &move, drop_wander_push);
            } else {
                vector_subtract(&move, &drop->target, &drop->position);
                vector_set_length(&move, &move, drop_wander_push);
            }
            vector_add(&drop->velocity, &drop->velocity, &move);
            vector_set_length(&drop->velocity, &drop->velocity,
                              drop_wander_speed);
            vector_copy3(&move, &drop->velocity);
        } else {
            vector_copy3(&move, &drop->velocity);
        }
        drop->target.y += drop_rise;
        break;
    case DROP_HOMING:
    case DROP_CLOSING:
        drop_steer(&move, drop);
        break;
    case DROP_PULLED: {
        // @bug memory: with the player's first slot empty, carried is null
        unsigned short kind = carried->kind;
        Vector to;
        if (kind == ITEM_NCHAK || kind == ITEM_FLAIL || kind == ITEM_ROD3 ||
            kind == ITEM_ROD2 || kind == ITEM_ROD || kind == ITEM_E_NCHAK ||
            kind == ITEM_E_FLAIL || kind == ITEM_E_FLAIL2 ||
            kind == ITEM_E_ROD3 || kind == ITEM_E_ROD2 || kind == ITEM_E_ROD) {
            vector_copy3(&to, &carried->points[0]);
        } else {
            vector_copy3(&to, &carried->positions[0]);
        }
        vector_subtract(&move, &to, &drop->position);
        // @bug arithmetic: the step that ends the pull divides by 0 here
        // first, and leaves the drop's position infinite or NaN.
        // drops_pull_end frees the drop before it is drawn
        vector_scale(&move, &move, 1.0F / drops_pull_steps);
        break;
    }
    }
    vector_add(&drop->position, &drop->position, &move);
}

// turn and tilt limit per step and its increase during the final approach
#define DROP_STEER_LIMIT (TURN_RADIANS / 30)
#define DROP_STEER_LIMIT_GROWTH (TURN_RADIANS / 720)

#define DROP_HOMING_SPEED 0.3F

// turn toward the player and write the new velocity to both drop and out
void drop_steer(Vector *out, Drop *drop)
{
    float tilt_limit;
    float turn_limit;
    Vector to;
    Vector direction;
    Vector forward;
    float tilt;
    float turn;
    if (drop->state == DROP_HOMING) {
        tilt_limit = DROP_STEER_LIMIT;
        turn_limit = tilt_limit;
    } else {
        tilt_limit = drop->steps * DROP_STEER_LIMIT_GROWTH + DROP_STEER_LIMIT;
        turn_limit = tilt_limit;
    }
    floats3_copy(&drop->target.x, &units[0].points[0].x);
    floats3_copy(&to.x, &drop->target.x);
    floats3_subtract(&to.x, &to.x, &drop->position.x);
    float *z_row = &drop->matrix.m[8];
    vector_normalize(&forward, (Vector *)z_row);
    vector_normalize(&direction, &to);
    vector_turn_and_tilt(&forward, &direction, &tilt, &turn);
    if (tilt > 0.0F) {
        if (tilt > tilt_limit) {
            tilt = tilt_limit;
        }
    } else if (tilt < -tilt_limit) {
        tilt = -tilt_limit;
    }
    if (turn > 0.0F) {
        if (turn > turn_limit) {
            turn = turn_limit;
        }
    } else if (turn < -turn_limit) {
        turn = -turn_limit;
    }
    matrix_load(&drop->matrix);
    matrix_rotate_y_radians(turn);
    matrix_rotate_x_radians(tilt);
    matrix_current_get(&drop->matrix);
    floats3_copy(&out->x, z_row);
    vector_set_length(out, out, DROP_HOMING_SPEED);
    floats3_copy(&drop->velocity.x, &out->x);
}

#define DROP_LIFE_SECONDS 10
#define DROP_FADE_STEPS 30 // the last of its life
#define DROP_FADE_START (steps_per_second * DROP_LIFE_SECONDS - DROP_FADE_STEPS)

#define DROP_GROWTH_STEPS 20 // the first of its throw

void drop_advance(Drop *drop)
{
    // @hack type: truncate lifetime to 16 bits
    if (drop->age > (unsigned short)(steps_per_second * DROP_LIFE_SECONDS)) {
        drop_clear(drop);
        return;
    }
    if (drop->age == DROP_FADE_START) {
        drop->state = DROP_FADING;
    }
    switch (drop->state) {
    case DROP_THROWN:
    case DROP_SLOWING:
        if (drop->age <= DROP_GROWTH_STEPS) {
            // @hack type: treat age as signed
            drop->growth = drop->opacity =
                (((float)(int)drop->age) * (1.0F / DROP_GROWTH_STEPS));
        }
        drop_move(drop);
        // @hack type: truncate counts to 16 bits
        if (drop->age == (unsigned short)SIXTIETHS_IN_STEPS(30)) {
            drop->state = DROP_SLOWING;
        } else if (drop->age >= (unsigned short)SIXTIETHS_IN_STEPS(60)) {
            drop->state = DROP_HOVERING;
            floats3_copy(&drop->target.x, &drop->position.x);
        }
        break;
    case DROP_HOVERING:
        drop->position.y += drop_rise;
        break;
    case DROP_FADING:
        // @hack type: signed difference
        drop->opacity = 1.0F - (int)(drop->age - DROP_FADE_START) *
                                   (1.0F / DROP_FADE_STEPS);
        break;
    case DROP_HOMING:
    case DROP_CLOSING:
    case DROP_PULLED:
        if (player_down()) {
            drop->state = DROP_HOVERING;
        }
        drop_move(drop);
        break;
    }
}

// steps between trail samples while slowing, hovering or fading
#define DROP_PAST_PERIOD 5

// phase increment and maximum displacement per step
#define DROP_BOB_TURN (TURN_RADIANS / 240)
#define DROP_BOB_HEIGHT 0.005F

void drops_step(void)
{
    unsigned int period = 1;
    if (units[0].family == UNIT_NO_FAMILY) {
        return;
    }
    if (unit_is_charging(&units[0]) && drops_pulling != 1 &&
        !player_charge_filled) {
        drops_pull_start();
    } else if (!unit_is_charging(&units[0]) && drops_pulling) {
        drops_pull_cancel();
    }
    for (Drop *drop = drops; drop < drops + DROPS; drop++) {
        if (!drop->state) {
            continue;
        }
        switch (drop->state) {
        case DROP_THROWN:
        case DROP_HOMING:
        case DROP_CLOSING:
        case DROP_PULLED:
            period = 1;
            break;
        case DROP_SLOWING:
        case DROP_HOVERING:
        case DROP_FADING:
            period = DROP_PAST_PERIOD;
            break;
        }
        if (drop->steps % period == 0) {
            for (int k = DROP_PAST_POINTS - 1; k > 0; k--) {
                floats3_copy(&drop->past[k].x, &drop->past[k - 1].x);
            }
            floats3_copy(&drop->past[0].x, &drop->position.x);
        }
        drop_advance(drop);
        if (units[0].family == UNIT_CHARACTER && units[0].record < CHARACTERS &&
            character_states[units[0].record].enabled) {
            drop->age++;
        }
        drop->steps++;
        drop->unk_38c++;
        drop->position.y += FLOAT_UNROUNDED(cos(FLOAT_STEP((double)drop->steps *
                                                           DROP_BOB_TURN))) *
                            DROP_BOB_HEIGHT;
        if (drop->state == DROP_HOVERING || drop->state == DROP_HOMING ||
            drop->state == DROP_CLOSING || drop->state == DROP_SLOWING) {
            drop_collect(drop);
        }
    }
    if (drops_pull_steps > 0) {
        drops_pull_steps--;
    } else if (drops_pull_steps == 0) {
        drops_pull_end();
    }
    if (drops_homing_wait > 0) {
        drops_homing_wait--;
    }
    Vector point;
    floats3_copy(&point.x, &units[0].points[0].x);
    int i;
    Drop *near = drops;
    for (i = 0; i < DROPS; i++, near++) {
        if (!near->state) {
            continue;
        }
        Vector away;
        floats3_subtract(&away.x, &point.x, &near->position.x);
        // @hack spelling: the negated comparison counts NaN as within reach
        if (!(vector_dot_inline(&away, &away) > DROP_HOMING_REACH_SQUARED)) {
            break;
        }
    }
    if (i == DROPS) {
        drops_homing_delay = DROPS_HOMING_DELAY_MOST;
    }
}

#define DROP_BODY_LEAD 0.02F // from the drop toward the camera
#define DROP_RIPPLE_LAG 0.05F // from the drop away from the camera

void drops_queue(void)
{
    Vector offset;
    Vector toward;
    Vector at;
    Matrix matrix;
    Model *model = (Model *)loaded_files[LOADED_MODEL].data;
    Drop *drop = drops;
    for (int i = 0; i < DROPS; i++, drop++) {
        float fade = 1.0F;
        if (!drop->state) {
            continue;
        }
        float width = drop->size * drop->growth * 2.0F;
        vector_subtract(&toward, &camera.position, &drop->position);
        vector_set_length(&offset, &toward, DROP_BODY_LEAD);
        vector_add(&at, &drop->position, &offset);
        float distance_squared =
            vector_distance_squared_inline(&camera.position, &drop->position);
        if (distance_squared < drop_hide_distance_squared) {
            continue;
        }
        if (distance_squared < drop_fade_distance_squared) {
            fade = 1.0F - (drop_fade_distance_squared - distance_squared) /
                              (drop_fade_distance_squared -
                               drop_hide_distance_squared);
            if (fade > 1.0F) {
                fade = 1.0F;
            } else if (fade < 0.0F) {
                fade = 0.0F;
            }
        }
        Vector &mapped = at;
        float alpha;
        if (drop->head) {
            if (drop->head->animations && !world_paused) {
                texture_animations_tick(drop->head->animations);
            }
            texture_animations_queue(&drop->head->states,
                                     drop->head->animations);
            alpha = drop->opacity * fade;
            matrix_load_base();
            matrix_product(&matrix_current, &camera_matrices.rotation,
                           &matrix_current);
            matrix_rotate_z_radians(drop->roll);
            matrix_current.m[12] += drop->position.x;
            matrix_current.m[13] += drop->position.y;
            matrix_current.m[14] += drop->position.z;
            matrix_scale(width, width, width);
            matrix_current_get(&matrix);
            mesh_queue(model, drop->head->states, drop->head_mesh, &matrix,
                       alpha, DRAW_GROUP_FRAME);
            mesh_queue(model, drop->head->states, drop->head_mesh, &matrix,
                       alpha, DRAW_GROUP_BUFFER);
        }
        // offset the body toward the camera
        if (drop->body) {
            if (drop->body->animations && !world_paused) {
                texture_animations_tick(drop->body->animations);
            }
            texture_animations_queue(&drop->body->states,
                                     drop->body->animations);
            // @bug logic: body_opacity is always 0, so the body is queued
            // twice and never seen
            alpha = ((drop->body_opacity * drop->opacity)) * fade;
            matrix.m[12] = at.x;
            matrix.m[13] = mapped.y;
            matrix.m[14] = mapped.z;
            mesh_queue(model, drop->body->states, drop_body_meshes[drop->kind],
                       &matrix, alpha, DRAW_GROUP_FRAME);
            mesh_queue(model, drop->body->states, drop_body_meshes[drop->kind],
                       &matrix, alpha, DRAW_GROUP_BUFFER);
        }
        if (drop_ripples_ready) {
            float camera_distance_squared = vector_distance_squared_inline(
                &camera.position, &drop->position);
            if (camera_distance_squared < drop_ripple_distance_squared &&
                (drop->state == DROP_HOVERING || drop->state == DROP_SLOWING ||
                 drop->state == DROP_THROWN)) {
                float ripple_fade = 1.0F;
                if (camera_distance_squared >
                    drop_ripple_fade_distance_squared) {
                    ripple_fade =
                        1.0F - (camera_distance_squared -
                                drop_ripple_fade_distance_squared) /
                                   (drop_ripple_distance_squared -
                                    drop_ripple_fade_distance_squared);
                    if (ripple_fade > 1.0F) {
                        ripple_fade = 1.0F;
                    } else if (ripple_fade < 0.0F) {
                        ripple_fade = 0.0F;
                    }
                }
                unsigned short ripple = (drop->steps >> 1) % RIPPLE_TEXTURES +
                                        DROP_RIPPLE_MESH_FIRST;
                Distortion *distortion = distortion_new();
                // @bug logic: once distortion_new returns null, this return
                // leaves this drop's trail and every later drop undrawn
                if (!distortion) {
                    return;
                }
                vector_set_length(&offset, &toward, -DROP_RIPPLE_LAG);
                at.x = drop->position.x;
                at.x += offset.x;
                mapped.y = drop->position.y + offset.y;
                mapped.z = drop->position.z + offset.z;
                alpha = ((drop->opacity * fade)) * ripple_fade;
                float scale = drop_ripple_scale * width;
                matrix_load_base();
                matrix_product(&matrix_current, &camera_matrices.rotation,
                               &matrix_current);
                matrix_current.m[12] += at.x;
                matrix_current.m[13] += mapped.y;
                matrix_current.m[14] += mapped.z;
                matrix_scale(scale, scale, scale);
                matrix_current_get(&matrix);
                distortion->alpha = alpha;
                distortion->two_stages = 0;
                ModelNode *node =
                    model_node_distortion_queue(model, ripple, distortion);
                if (node && node->states) {
                    mesh_queue(model, node->states, ripple, &matrix, alpha,
                               DRAW_GROUP_FRAME);
                }
            }
        }
        drop_trail_queue(drop, width, drop->opacity * fade);
    }
}

// each vertex after the first two adds one triangle
#define DROP_TRAIL_TRIANGLES (2 * DROP_TRAIL_PAIRS - 2)

// the trail follows a Catmull-Rom spline through earlier positions. the strip
// faces the camera. half-width starts at width * trail_width. width and opacity
// taper to a tenth at the tail
void drop_trail_queue(Drop *drop, float width, float alpha)
{
    // @hack redundant: unused corners and sides at the tail
    Vector corners[4] = {{-1.0F, 1.0F, 0.0F, 1.0F},
                         {-1.0F, -1.0F, 0.0F, 1.0F},
                         {1.0F, 1.0F, 0.0F, 1.0F},
                         {1.0F, -1.0F, 0.0F, 1.0F}};
    float sides[4] = {0.0F, 1.0F, 0.0F, 1.0F};
    const Vector *points[8] = {&drop->position, &drop->position, &drop->past[0],
                               &drop->past[1],  &drop->past[2],  &drop->past[3],
                               &drop->past[4],  &drop->past[4]};
    int pair = 0;
    Vector color;
    vector_copy3(&color, &drop_trail_colors[drop->kind]);
    const LoadedFile *files = loaded_files;
    Model *model = (Model *)files[LOADED_MODEL].data;
    TextureStage *stage = material_stage_inline(
        model_file_mesh(model->file, drop_trail_meshes[drop->kind])
            ->parts[0]
            .material,
        0);
    Vector segment;
    Vector center;
    Vector across;
    Vector facing;
    Vector placed;
    Vector seen;
    matrix_transform_point(&camera_matrices.view, &seen.x, &drop->position.x);
    EffectVertex *vertex = drop->trail;
    for (int i = 0; i < DROP_PAST_POINTS; i++) {
        CurveSpan curve;
        vector_copy3(&curve.points[0], points[i]);
        vector_copy3(&curve.points[1], points[i + 1]);
        vector_copy3(&curve.points[2], points[i + 2]);
        vector_copy3(&curve.points[3], points[i + 3]);
        Vector previous;
        vector_copy3(&previous, points[i + 1]);
        for (int j = 1; j <= DROP_TRAIL_SPAN_SEGMENTS; j++) {
            float along = pair * (1.0F / DROP_TRAIL_PAIRS);
            float fade = 1.0F - along;
            // alpha already includes opacity, so opacity enters the fade twice
            color.w = (fade * alpha) * drop->opacity * 255.0F;
            float reach = drop->trail_width * fade * width;
            curve.t = j * (1.0F / DROP_TRAIL_SPAN_SEGMENTS);
            catmull_rom_point(&curve.point, &curve.points[0], &curve.points[1],
                              &curve.points[2], &curve.points[3], curve.t);
            vector_subtract(&segment, &curve.point, &previous);
            center.x = camera.position.x - previous.x;
            float z = previous.z;
            center.y = camera.position.y - previous.y;
            center.z = camera.position.z - z;
            vector_cross_inline(&across, &segment, &center);
            vector_set_length(&across, &across, reach);
            vector_cross_inline(&facing, &across, &segment);
            vector_normalize(&facing, &facing);
            matrix_load_base();
            Matrix axes;
            matrix_base_get(&axes);
            axes.m[0] = segment.x * 0.5F;
            axes.m[1] = segment.y * 0.5F;
            axes.m[2] = segment.z * 0.5F;
            axes.m[4] = across.x;
            axes.m[5] = across.y;
            axes.m[6] = across.z;
            axes.m[8] = facing.x;
            axes.m[9] = facing.y;
            axes.m[10] = facing.z;
            center.x = (curve.point.x + previous.x) * 0.5F;
            center.y = (curve.point.y + previous.y) * 0.5F;
            center.z = (curve.point.z + previous.z) * 0.5F;
            matrix_translate(&center.x);
            matrix_product(&matrix_current, &axes, &matrix_current);
            float *out = &placed.x;
            int k = 0;
            unsigned int packed =
                D3DCOLOR_ARGB((unsigned int)FLOAT_WORD(color.w),
                              (unsigned int)FLOAT_WORD(color.x),
                              (unsigned int)FLOAT_WORD(color.y),
                              (unsigned int)FLOAT_WORD(color.z));
            for (; k < 2; k++) {
                matrix_current_transform_point(out, &corners[k].x);
                vertex->x = placed.x;
                vertex->y = placed.y;
                vertex->z = placed.z;
                vertex->u = vertex->u1 = along;
                vertex->color = packed;
                vertex->v = vertex->v1 = sides[k];
                vertex++;
            }
            vector_copy3(&previous, &curve.point);
            pair++;
        }
    }
    drop->trail_draw.count = DROP_TRAIL_TRIANGLES;
    drop->trail_draw.vertices = drop->trail;
    drop->trail_draw.matrix = &matrix_base;
    drop->trail_draw.texture = stage->texture;
    drop->trail_draw.alpha_texture = 0;
    drop->trail_draw.blend_mode = BLEND_MODE_ADD_ALPHA;
    drop->trail_draw.combiner = COMBINER_TEXTURE;
    drop->trail_draw.depth_test = 1;
    drop->trail_draw.blend_op = BLEND_OP_ADD;
    DrawItem item;
    item.argument = (DrawArgument)&drop->trail_draw;
    item.function = DRAW_CALLBACK(vertex_strip_draw);
    item.key.depth = seen.z;
    draw_queue_roots[DRAW_GROUP_FRAME][DRAW_FAR_FIRST] =
        draw_queue_node_add(draw_queue_roots[DRAW_GROUP_FRAME][DRAW_FAR_FIRST],
                            &item, DRAW_FAR_FIRST);
}

void drops_pull_start(void)
{
    int pulled = 0;
    for (Drop *drop = drops; drop < drops + DROPS; drop++) {
        if (drop->state == DROP_HOVERING || drop->state == DROP_SLOWING ||
            drop->state == DROP_FADING) {
            drop->state = DROP_PULLED;
            pulled = 1;
        }
    }
    if (pulled) {
        drops_pulling = 1;
        drops_pull_steps = SIXTIETHS_IN_STEPS(10);
    }
}

void drops_pull_cancel(void)
{
    for (Drop *drop = drops; drop < drops + DROPS; drop++) {
        if (drop->state == DROP_PULLED) {
            drop->state = DROP_HOVERING;
        }
    }
    drops_pulling = 0;
    drops_pull_steps = -1;
}

// spend the pulled drops on charge and play the matching effect
void drops_pull_end(void)
{
    int filled = 0;
    for (Drop *drop = drops; drop < drops + DROPS; drop++) {
        if (drop->state == DROP_PULLED) {
            if (player_charge_raise(drop->amount, drop->kind)) {
                filled = 1;
            }
            drop_clear(drop);
        }
    }
    drops_pulling = 0;
    drops_pull_steps = -1;
    if (filled) {
        effect_request(EFFECT_CHARGE_RISING, &units[0], 0, 0);
        effect_request(EFFECT_CHARGE_FULL, &units[0], 0, 1);
        player_charge_filled = 1;
    } else {
        effect_request(EFFECT_CHARGE_RISING, &units[0], 0, 1);
    }
}

void drops_home(void)
{
    if (units[0].family == UNIT_NO_FAMILY) {
        return;
    }
    Drop *drop = drops;
    for (int i = 0; i < DROPS; i++, drop++) {
        if (drop->state) {
            drop->state = DROP_HOMING;
            drop_face(drop, &units[0].points[0]);
        }
    }
}

// random turn and tilt ranges for drop_face
#define DROP_FACE_TURN QUARTER_TURN_RADIANS
#define DROP_FACE_TILT (TURN_RADIANS / 8) // upward

// aim at point with a random sideways and upward offset
void drop_face(Drop *drop, const Vector *point)
{
    Matrix *matrix = &drop->matrix;
    Vector side;
    Vector direction;
    Vector up;
    Vector apart;
    floats3_copy(&drop->target.x, &point->x);
    floats3_copy(&apart.x, &drop->target.x);
    floats3_subtract(&apart.x, &apart.x, &drop->position.x);
    vector_normalize(&direction, &apart);
    vector_cross_inline(&side, &axis_y, &direction);
    vector_normalize(&side, &side);
    vector_cross_inline(&up, &direction, &side);
    vector_normalize(&up, &up);
    matrix_base_get(matrix);
    matrix_set_axes(matrix, &side, &up, &direction);
    matrix_load(matrix);
    matrix_rotate_y_radians((random_fraction() - 0.5F) * DROP_FACE_TURN);
    matrix_rotate_x_radians(-(random_fraction() * DROP_FACE_TILT));
    matrix_current_get(matrix);
}
