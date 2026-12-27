// the draws of EFFECT_FU_SYURI and EFFECT_GLINT

#include "camera/view.h"
#include "effect/draw.h"
#include "effect/effect.h"
#include "game/frame.h"
#include "lighting/fog.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "ui/pulse.h"
#include "unit/kinds.h"
#include "unit/unit.h"

// EFFECT_FU_SYURI draws nothing
void effect_fu_syuri_draw(Effect *effect)
{
    if (effect->fu_syuri_words.state) {
        effect_release(effect);
    }
}

// a glint faces the camera, 0.1 nearer to it than the glint's point on the
// unit. its alpha falls from high to low over a second, and rises back over the
// next. high and low are in 255ths
void effect_glint_draw(Effect *effect)
{
    Vector locations_44[3] = {{-0.0321F, 0.0009F, -0.6051F, 1.0F},
                              {0.057F, 0.0F, -0.503F, 1.0F},
                              {0.038F, 0.0F, -0.386F, 1.0F}};
    Vector location_df = {-0.03F, 0.0F, -0.25F, 1.0F};
    Vector location_95 = {0.0006F, 0.0F, -0.44F, 1.0F};
    Vector location_19 = {0.0F, 0.0451F, 0.2688F, 1.0F};
    Vector location_4d = {0.0F, 0.20142F, 0.17321F, 1.0F};
    Unit *unit = effect->unit;
    unsigned char shown = unit->shown;
    int part = 0;
    int count = 1;
    if (!shown) {
        return;
    }
    Vector *points;
    int low;
    int high;
    float strength;
    // @hack redundant: all cases but CHAR_ARIO's set part to the zero it holds
    switch (unit->family) {
    case UNIT_CHARACTER:
        switch (unit->kind) {
        case CHAR_HAMU:
            part = 0;
            points = &location_19;
            high = 220;
            low = 160;
            strength = 1.0F;
            break;
        case CHAR_ARIO:
            part = 1;
            points = &location_4d;
            high = 220;
            low = 160;
            strength = 1.0F;
            break;
        }
        break;
    case UNIT_ITEM:
        switch (unit->kind) {
        case ITEM_HAMMER:
        case ITEM_E_HAMMER:
        case ITEM_E_HAMMER2:
            part = 0;
            points = locations_44;
            if (effect->glint_words.hammer_level > 0) {
                count = 3;
            }
            high = 140;
            low = 90;
            strength = 0.6F;
            break;
        case ITEM_ZANBA:
        case ITEM_E_ZANBA:
        case ITEM_E_ZANBA2:
        case ITEM_E_ZANBA3:
            part = 0;
            points = &location_95;
            high = 140;
            low = 90;
            strength = 0.6F;
            break;
        case ITEM_HAM:
            part = 0;
            points = &location_df;
            high = 140;
            low = 90;
            strength = 0.6F;
            break;
        }
        break;
    }
    // @bug uninitialized: unsupported units leave low, high, strength and
    // points unset. effect_glint_start can accept these units, as can
    // effect_item_glow_start for EFFECT_ITEM_GLOW_HAMMER and
    // EFFECT_ITEM_GLOW_ZANBA
    matrix_load_at(unit->matrices, unit->position);
    matrix_multiply(&effect->unit->matrices[UNIT_OWN_MATRICES + part]);
    __declspec(align(16)) Matrix space;
    matrix_copy_rotation(space.m, matrix_current.m);
    Vector *at = &effect->unit->points[part];
    space.m[12] = at->x;
    space.m[13] = at->y;
    space.m[14] = at->z;
    effect->glint.scale.w = pulse(effect->age, high, low, steps_per_second) *
                            strength * (1.0F / 255.0F);
    effect->glint.scale.w *= fog_visibility(&effect->unit->positions[0]);
    effect->glint.scale.w *= effect->unit->alpha;
    for (int i = 0; i < count; i++) {
        Vector point;
        Vector toward;
        Vector nearer;
        int turn;
        int tilt;
        __declspec(align(16)) Matrix matrix;
        point_transform_inline(&point.x, &points->x, &space);
        camera_facing(&point, &toward, &tilt, &turn);
        vector_set_length(&nearer, &toward, 0.1F);
        point.x = point.x + nearer.x;
        point.y = point.y + nearer.y;
        point.z = point.z + nearer.z;
        matrix_load_base();
        matrix_rotate_y(turn);
        matrix_rotate_x(tilt);
        matrix_move(&point.x);
        matrix_scale_by(&effect->glint.scale.x);
        matrix_current_get(&matrix);
        mesh_queue(effect->model, 0, effect->frame, &matrix,
                   effect->glint.scale.w, DRAW_GROUP_FRAME);
        points++;
    }
}
