#include <math.h>
#include <stddef.h>
#include "lighting/light_fade.h"
#include "lighting/light_group.h"
#include "lighting/lighting.h"
#include "math/angle.h"
#include "math/vector.h"

void light_fade_cone(LightFade *fade, float from_share, float to_share);
void light_fade_pulsing_point(LightFade *fade, float from_share,
                              float to_share);
void light_fade_flickering_cone(LightFade *fade, float from_share,
                                float to_share);
void light_fade_lighting_box(LightFade *fade, float from_share, float to_share);
void light_fade_faded_cone(LightFade *fade, float from_share, float to_share);

#define LIGHT_POINT_FLOATS                                                     \
    ((int)(offsetof(LightPoint, flicker) / sizeof(float)))

void light_fade_apply(LightFade *fade)
{
    float from_share;
    float to_share;
    if (fade->steps) {
        from_share = (float)fade->left / (float)fade->steps;
        to_share = 1.0F - from_share;
    } else {
        from_share = 0.0F;
        to_share = 1.0F;
    }
    LightSource **pair = fade->pair;
    fade->blend.on = 1;
    fade->blend.values = fade->blended;
    fade->blend.kind = pair[0]->kind;
    fade->blend.reach = pair[0]->reach * from_share + pair[1]->reach * to_share;
    switch (fade->blend.kind) {
    case LIGHT_POINT:
    case LIGHT_ATTENUATED_POINT:
    case LIGHT_AIMED_POINT: {
        float *values = fade->blend.values;
        float *from = pair[0]->values;
        float *to = pair[1]->values;
        for (int i = 0; i < LIGHT_POINT_FLOATS; i++) {
            values[i] = from[i] * from_share + to[i] * to_share;
        }
        break;
    }
    case LIGHT_CONE:
        light_fade_cone(fade, from_share, to_share);
        break;
    case LIGHT_BOX:
    case LIGHT_BOX_OPEN:
        light_fade_lighting_box(fade, from_share, to_share);
        break;
    case LIGHT_FADED_CONE:
        light_fade_faded_cone(fade, from_share, to_share);
        break;
    case LIGHT_PULSING_POINT:
        light_fade_pulsing_point(fade, from_share, to_share);
        break;
    case LIGHT_FLICKERING_CONE:
        light_fade_flickering_cone(fade, from_share, to_share);
        break;
    }
}

void light_fade_cone(LightFade *fade, float from_share, float to_share)
{
    LightCone *out = (LightCone *)fade->blended;
    LightCone *from = fade->light->cone;
    LightCone *to = fade->sibling->cone;
    Vector x_axis = {1.0F, 0.0F, 0.0F, 0.0F};
    out->color[0] = from->color[0] * from_share + to->color[0] * to_share;
    out->color[1] = from->color[1] * from_share + to->color[1] * to_share;
    out->color[2] = from->color[2] * from_share + to->color[2] * to_share;
    out->position[0] =
        from->position[0] * from_share + to->position[0] * to_share;
    out->position[1] =
        from->position[1] * from_share + to->position[1] * to_share;
    out->position[2] =
        from->position[2] * from_share + to->position[2] * to_share;
    out->attenuation.constant = from->attenuation.constant * from_share +
                                to->attenuation.constant * to_share;
    out->attenuation.linear = from->attenuation.linear * from_share +
                              to->attenuation.linear * to_share;
    out->attenuation.quadratic = from->attenuation.quadratic * from_share +
                                 to->attenuation.quadratic * to_share;
    Vector from_way, to_way, way;
    float from_turn = angle_radians(from->turn - ANGLE_HALF_TURN);
    float from_tilt = angle_radians(from->tilt);
    from_way.x = sinf(from_turn) * cosf(from_tilt);
    from_way.y = -sinf(from_tilt);
    from_way.z = cosf(from_turn) * cosf(from_tilt);
    float to_turn = angle_radians(to->turn - ANGLE_HALF_TURN);
    float to_tilt = angle_radians(to->tilt);
    to_way.x = sinf(to_turn) * cosf(to_tilt);
    to_way.y = -sinf(to_tilt);
    to_way.z = cosf(to_turn) * cosf(to_tilt);
    way.x = from_way.x * from_share + to_way.x * to_share;
    way.y = from_way.y * from_share + to_way.y * to_share;
    way.z = from_way.z * from_share + to_way.z * to_share;
    float tilt, turn;
    // vector_turn_and_tilt gives radians. its turn is a quarter turn past a
    // DirectionalLight's
    vector_turn_and_tilt(&x_axis, &way, &tilt, &turn);
    out->tilt = angle_from_radians_unwrapped(tilt) & (ANGLE_TURN - 1);
    out->turn = (angle_from_radians_unwrapped(turn) - ANGLE_TURN / 4) &
                (ANGLE_TURN - 1);
    // @bug uninitialized: theta and phi keep the previous slot values or zero.
    // a cone with zero theta lights nothing
}

#define LIGHT_PULSING_POINT_FLOATS                                             \
    ((int)(offsetof(LightPoint, flicker.blinks) / sizeof(float)))

void light_fade_pulsing_point(LightFade *fade, float from_share, float to_share)
{
    float *from = fade->light->values;
    float *to = fade->sibling->values;
    for (int i = 0; i < LIGHT_PULSING_POINT_FLOATS; i++) {
        fade->blended[i] = from[i] * from_share + to[i] * to_share;
    }
    // @bug uninitialized: only level is blended. other flicker fields retain
    // old slot values or zero. a zero span makes light_pulsing_add divide by
    // zero unless paused
}

void light_fade_flickering_cone(LightFade *fade, float from_share,
                                float to_share)
{
    LightFlickeringCone *out = (LightFlickeringCone *)fade->blended;
    LightFlickeringCone *from = fade->light->flickering_cone;
    LightFlickeringCone *to = fade->sibling->flickering_cone;
    Vector x_axis = {1.0F, 0.0F, 0.0F, 0.0F};
    out->color[0] = from->color[0] * from_share + to->color[0] * to_share;
    out->color[1] = from->color[1] * from_share + to->color[1] * to_share;
    out->color[2] = from->color[2] * from_share + to->color[2] * to_share;
    out->position[0] =
        from->position[0] * from_share + to->position[0] * to_share;
    out->position[1] =
        from->position[1] * from_share + to->position[1] * to_share;
    out->position[2] =
        from->position[2] * from_share + to->position[2] * to_share;
    out->attenuation.constant = from->attenuation.constant * from_share +
                                to->attenuation.constant * to_share;
    out->attenuation.linear = from->attenuation.linear * from_share +
                              to->attenuation.linear * to_share;
    out->attenuation.quadratic = from->attenuation.quadratic * from_share +
                                 to->attenuation.quadratic * to_share;
    out->flicker.level =
        from->flicker.level * from_share + to->flicker.level * to_share;
    Vector from_way, to_way, way;
    float from_turn = angle_radians(from->turn - ANGLE_HALF_TURN);
    float from_tilt = angle_radians(from->tilt);
    from_way.x = sinf(from_turn) * cosf(from_tilt);
    from_way.y = -sinf(from_tilt);
    from_way.z = cosf(from_turn) * cosf(from_tilt);
    float to_turn = angle_radians(to->turn - ANGLE_HALF_TURN);
    float to_tilt = angle_radians(to->tilt);
    to_way.x = sinf(to_turn) * cosf(to_tilt);
    to_way.y = -sinf(to_tilt);
    to_way.z = cosf(to_turn) * cosf(to_tilt);
    way.x = from_way.x * from_share + to_way.x * to_share;
    way.y = from_way.y * from_share + to_way.y * to_share;
    way.z = from_way.z * from_share + to_way.z * to_share;
    float tilt, turn;
    vector_turn_and_tilt(&x_axis, &way, &tilt, &turn);
    out->tilt = angle_from_radians_unwrapped(tilt) & (ANGLE_TURN - 1);
    out->turn = (angle_from_radians_unwrapped(turn) - ANGLE_TURN / 4) &
                (ANGLE_TURN - 1);
    // @bug uninitialized: theta, phi and flicker fields except level retain old
    // slot values or zero. zero theta lights nothing. with nonzero theta, a
    // zero span makes light_cone_flickering_add divide by zero unless paused
}

void light_fade_lighting_box(LightFade *fade, float from_share, float to_share)
{
    LightingBox *out = (LightingBox *)fade->blended;
    LightingBox *from = fade->light->box;
    LightingBox *to = fade->sibling->box;
    Vector x_axis = {1.0F, 0.0F, 0.0F, 0.0F};
    out->set.ambient[0] =
        from->set.ambient[0] * from_share + to->set.ambient[0] * to_share;
    out->set.ambient[1] =
        from->set.ambient[1] * from_share + to->set.ambient[1] * to_share;
    out->set.ambient[2] =
        from->set.ambient[2] * from_share + to->set.ambient[2] * to_share;
    out->box.size[0] =
        from->box.size[0] * from_share + to->box.size[0] * to_share;
    out->box.size[1] =
        from->box.size[1] * from_share + to->box.size[1] * to_share;
    out->box.size[2] =
        from->box.size[2] * from_share + to->box.size[2] * to_share;
    out->box.angles[0] =
        from->box.angles[0] * from_share + to->box.angles[0] * to_share;
    out->box.angles[1] =
        from->box.angles[1] * from_share + to->box.angles[1] * to_share;
    out->box.angles[2] =
        from->box.angles[2] * from_share + to->box.angles[2] * to_share;
    out->box.position[0] =
        from->box.position[0] * from_share + to->box.position[0] * to_share;
    out->box.position[1] =
        from->box.position[1] * from_share + to->box.position[1] * to_share;
    out->box.position[2] =
        from->box.position[2] * from_share + to->box.position[2] * to_share;
    Vector from_way, to_way, way;
    float from_turn = angle_radians(from->turn - ANGLE_HALF_TURN);
    float from_tilt = angle_radians(from->tilt);
    from_way.x = sinf(from_turn) * cosf(from_tilt);
    from_way.y = -sinf(from_tilt);
    from_way.z = cosf(from_turn) * cosf(from_tilt);
    float to_turn = angle_radians(to->turn - ANGLE_HALF_TURN);
    float to_tilt = angle_radians(to->tilt);
    to_way.x = sinf(to_turn) * cosf(to_tilt);
    to_way.y = -sinf(to_tilt);
    to_way.z = cosf(to_turn) * cosf(to_tilt);
    way.x = from_way.x * from_share + to_way.x * to_share;
    way.y = from_way.y * from_share + to_way.y * to_share;
    way.z = from_way.z * from_share + to_way.z * to_share;
    float tilt, turn;
    vector_turn_and_tilt(&x_axis, &way, &tilt, &turn);
    out->tilt = angle_from_radians_unwrapped(tilt) & (ANGLE_TURN - 1);
    out->turn = (angle_from_radians_unwrapped(turn) - ANGLE_TURN / 4) &
                (ANGLE_TURN - 1);
    for (int i = 0; i < LIGHTING_SET_LIGHTS; i++) {
        DirectionalLight *from_light = &from->set.lights[i];
        DirectionalLight *to_light = &to->set.lights[i];
        DirectionalLight *out_light = &out->set.lights[i];
        if (from_light->on == 1) {
            if (to_light->on == 1) {
                out_light->on = 1;
                out_light->color[0] = from_light->color[0] * from_share +
                                      to_light->color[0] * to_share;
                out_light->color[1] = from_light->color[1] * from_share +
                                      to_light->color[1] * to_share;
                out_light->color[2] = from_light->color[2] * from_share +
                                      to_light->color[2] * to_share;
                float from_light_turn =
                    angle_radians(from_light->turn - ANGLE_HALF_TURN);
                float from_light_tilt = angle_radians(from_light->tilt);
                from_way.x = sinf(from_light_turn) * cosf(from_light_tilt);
                from_way.y = -sinf(from_light_tilt);
                from_way.z = cosf(from_light_turn) * cosf(from_light_tilt);
                float to_light_turn =
                    angle_radians(to_light->turn - ANGLE_HALF_TURN);
                float to_light_tilt = angle_radians(to_light->tilt);
                to_way.x = sinf(to_light_turn) * cosf(to_light_tilt);
                to_way.y = -sinf(to_light_tilt);
                to_way.z = cosf(to_light_turn) * cosf(to_light_tilt);
                way.x = from_way.x * from_share + to_way.x * to_share;
                way.y = from_way.y * from_share + to_way.y * to_share;
                way.z = from_way.z * from_share + to_way.z * to_share;
                vector_turn_and_tilt(&x_axis, &way, &tilt, &turn);
                out_light->tilt =
                    angle_from_radians_unwrapped(tilt) & (ANGLE_TURN - 1);
                out_light->turn =
                    (-ANGLE_TURN / 4 -
                     (int)((turn * ANGLE_TURN) * (-1.0F / TURN_RADIANS))) &
                    (ANGLE_TURN - 1);
            } else {
                out_light->on = 1;
                out_light->color[0] = from_light->color[0] * from_share;
                out_light->color[1] = from_light->color[1] * from_share;
                out_light->color[2] = from_light->color[2] * from_share;
                out_light->tilt = from_light->tilt;
                out_light->turn = from_light->turn;
            }
        } else if (to_light->on == 1) {
            out_light->on = 1;
            out_light->color[0] = to_light->color[0] * to_share;
            out_light->color[1] = to_light->color[1] * to_share;
            out_light->color[2] = to_light->color[2] * to_share;
            out_light->tilt = to_light->tilt;
            out_light->turn = to_light->turn;
        } else {
            out_light->on = 0;
        }
    }
    // @bug uninitialized: no blend writes faces, so the mask stays zero and
    // LIGHT_BOX_OPEN goes dark during a fade
}

void light_fade_faded_cone(LightFade *fade, float from_share, float to_share)
{
    LightFadedCone *out = (LightFadedCone *)fade->blended;
    LightFadedCone *from = fade->light->faded_cone;
    LightFadedCone *to = fade->sibling->faded_cone;
    Vector x_axis = {1.0F, 0.0F, 0.0F, 0.0F};
    out->color[0] = from->color[0] * from_share + to->color[0] * to_share;
    out->color[1] = from->color[1] * from_share + to->color[1] * to_share;
    out->color[2] = from->color[2] * from_share + to->color[2] * to_share;
    out->position[0] =
        from->position[0] * from_share + to->position[0] * to_share;
    out->position[1] =
        from->position[1] * from_share + to->position[1] * to_share;
    out->position[2] =
        from->position[2] * from_share + to->position[2] * to_share;
    out->theta = from->theta * from_share + to->theta * to_share;
    out->phi = from->phi * from_share + to->phi * to_share;
    Vector from_way, to_way, way;
    float from_turn = angle_radians(from->turn - ANGLE_HALF_TURN);
    float from_tilt = angle_radians(from->tilt);
    from_way.x = sinf(from_turn) * cosf(from_tilt);
    from_way.y = -sinf(from_tilt);
    from_way.z = cosf(from_turn) * cosf(from_tilt);
    float to_turn = angle_radians(to->turn - ANGLE_HALF_TURN);
    float to_tilt = angle_radians(to->tilt);
    to_way.x = sinf(to_turn) * cosf(to_tilt);
    to_way.y = -sinf(to_tilt);
    to_way.z = cosf(to_turn) * cosf(to_tilt);
    way.x = from_way.x * from_share + to_way.x * to_share;
    way.y = from_way.y * from_share + to_way.y * to_share;
    way.z = from_way.z * from_share + to_way.z * to_share;
    float tilt, turn;
    vector_turn_and_tilt(&x_axis, &way, &tilt, &turn);
    out->tilt = angle_from_radians_unwrapped(tilt) & (ANGLE_TURN - 1);
    out->turn = (angle_from_radians_unwrapped(turn) - ANGLE_TURN / 4) &
                (ANGLE_TURN - 1);
}
