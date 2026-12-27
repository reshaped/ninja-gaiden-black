#include "lighting/effect_light.h"
#include "lighting/node_light.h"
#include "math/vector.h"

int effect_light_take(const PointLight *light, int steps)
{
    int index = -1;
    for (unsigned int i = 0; i < EFFECT_LIGHTS; i++) {
        if (!effect_lights[i].taken) {
            effect_lights[i].taken = 1;
            effect_lights[i].steps = steps;
            effect_lights[i].left = steps;
            effect_lights[i].light = *light;
            index = i;
            break;
        }
    }
    return index;
}

int effect_light_release(int index)
{
    if (index < 0 || index >= EFFECT_LIGHTS) {
        return 0;
    }
    if (effect_lights[index].taken != 1) {
        return 0;
    }
    effect_lights[index].taken = 0;
    return 1;
}

int effect_light_set(int index, const PointLight *light)
{
    if (index < 0 || index >= EFFECT_LIGHTS) {
        return 0;
    }
    if (!effect_lights[index].taken) {
        return 0;
    }
    effect_lights[index].light = *light;
    return 1;
}

int effect_light_set_color(int index, float red, float green, float blue)
{
    if (index < 0 || index >= EFFECT_LIGHTS) {
        return 0;
    }
    if (!effect_lights[index].taken) {
        return 0;
    }
    effect_lights[index].light.color[0] = red;
    effect_lights[index].light.color[1] = green;
    effect_lights[index].light.color[2] = blue;
    return 1;
}

int effect_light_steps_left(int index)
{
    if (index < 0 || index >= EFFECT_LIGHTS) {
        return 0;
    }
    if (!effect_lights[index].taken) {
        return -1;
    }
    return effect_lights[index].left;
}

void effect_lights_count_down(void)
{
    for (unsigned int i = 0; i < EFFECT_LIGHTS; i++) {
        if (effect_lights[i].taken == 1) {
            if (effect_lights[i].left == 0) {
                effect_lights[i].taken = 0;
            } else {
                effect_lights[i].left--;
            }
        }
    }
}

// initial squared distance before finding a light at this priority
#define FIND_START_SQUARED 65535.0F

int effect_light_find(const Vector *point, int *found, int group)
{
    int nearest[EFFECT_LIGHT_PRIORITIES];
    float nearest_squared[EFFECT_LIGHT_PRIORITIES];
    for (int i = 0; i < EFFECT_LIGHT_PRIORITIES; i++) {
        nearest[i] = -1;
        // @bug logic: this starting distance excludes lights 256 units or more
        // away even if their range reaches the node
        nearest_squared[i] = FIND_START_SQUARED;
    }
    for (unsigned int i = 0; i < EFFECT_LIGHTS; i++) {
        if (effect_lights[i].taken == 1 &&
            effect_lights[i].light.group == group) {
            Vector position;
            position.x = effect_lights[i].light.position[0];
            position.y = effect_lights[i].light.position[1];
            position.z = effect_lights[i].light.position[2];
            float reach = effect_lights[i].light.range + point->w;
            Vector offset;
            offset.x = point->x - position.x;
            offset.y = point->y - position.y;
            offset.z = point->z - position.z;
            float squared = vector_dot_inline(&offset, &offset);
            if (reach * reach > squared) {
                int priority = effect_lights[i].light.priority;
                if (nearest_squared[priority] > squared) {
                    nearest_squared[priority] = squared;
                    nearest[priority] = i;
                }
            }
        }
    }
    for (unsigned int left = EFFECT_LIGHT_PRIORITIES; left > 0; left--) {
        if (nearest[left - 1] >= 0) {
            *found = nearest[left - 1];
            return 1;
        }
    }
    return 0;
}

void node_light_from_effect_light(int index)
{
    if (index < 0 || index >= EFFECT_LIGHTS) {
        return;
    }
    const EffectLight *from = &effect_lights[index];
    NodeLight *to;
    if (from->light.group) {
        to = &node_lights[NODE_LIGHT_EFFECT + 1];
        node_lights_used[NODE_LIGHT_EFFECT + 1] = 1;
    } else {
        to = &node_lights[NODE_LIGHT_EFFECT];
        node_lights_used[NODE_LIGHT_EFFECT] = 1;
    }
    to->kind = NODE_LIGHT_POINT;
    to->color[0] = from->light.color[0];
    to->color[1] = from->light.color[1];
    to->color[2] = from->light.color[2];
    to->position[0] = from->light.position[0];
    to->position[1] = from->light.position[1];
    to->position[2] = from->light.position[2];
    to->attenuation.constant = from->light.attenuation[0];
    to->attenuation.linear = from->light.attenuation[1];
    to->attenuation.quadratic = from->light.attenuation[2];
    to->range = from->light.range;
}
