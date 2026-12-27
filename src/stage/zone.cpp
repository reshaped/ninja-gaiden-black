// a zone of turned boxes, stepped by whether a point lies in one of them

#include "map/frame.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "math/transform.h"
#include "math/vector.h"
#include "scene/scene.h"
#include "stage/zone.h"
#include "ui/chapter_screen.h"

int box_zone_step(const float *point, BoxZone *zone)
{
    if (scene_current != SCENE_NONE) {
        zone->state = ZONE_OFF;
        return ZONE_OFF;
    }
    if (chapter_screen_state != CHAPTER_SCREEN_IDLE) {
        zone->state = ZONE_OFF;
        return ZONE_OFF;
    }
    // @hack redundant: twelve vectors nothing reads, initialized as eleven
    Vector unread[12] = {{0}, {0}, {0}, {0}, {0}, {0}, {0}, {0}, {0}, {0}, {0}};
    Vector local;
    point_transform_inline(&local.x, point,
                           &map_frames[map_frame_current].from_world);
    ZoneBox *box = zone->boxes;
    __declspec(align(16)) Matrix to_box;
    for (unsigned int i = 0; i < zone->count; i++, box++) {
        matrix_copy_inline(&to_box, &matrix_base);
        matrix_translate_xyz_in(box->size[0] * -0.5F, box->size[1] * -0.5F,
                                box->size[2] * -0.5F, &to_box);
        matrix_rotate_z_angle_in(&to_box,
                                 angle_from_degrees_negated(box->turn[2]));
        matrix_rotate_x_angle_in(&to_box,
                                 angle_from_degrees_negated(box->turn[0]));
        matrix_rotate_y_angle_in(&to_box,
                                 angle_from_degrees_negated(box->turn[1]));
        matrix_translate_xyz_in(-box->corner[0], -box->corner[1],
                                -box->corner[2], &to_box);
        // the point in the box's own axes, from its middle
        Vector in;
        point_transform_inline(&in.x, &local.x, &to_box);
        if (in.x < 0.0F) {
            in.x = -in.x;
        }
        if (in.y < 0.0F) {
            in.y = -in.y;
        }
        if (in.z < 0.0F) {
            in.z = -in.z;
        }
        if (in.x <= box->size[0] * 0.5F && in.y <= box->size[1] * 0.5F &&
            in.z <= box->size[2] * 0.5F) {
            switch (zone->state) {
            case ZONE_ENTER:
            case ZONE_ENTERING:
                if (--zone->timer > 0) {
                    zone->state = ZONE_ENTERING;
                    break;
                }
                zone->state = ZONE_IN;
                zone->timer = 0;
                break;
            case ZONE_LEAVE:
            case ZONE_LEAVING:
                zone->timer = zone->steps - zone->timer;
                zone->state = ZONE_ENTER;
                break;
            case ZONE_OUT:
                zone->timer = zone->steps;
                zone->state = ZONE_ENTER;
                break;
            case ZONE_OFF:
                zone->state = ZONE_IN;
                zone->timer = 0;
                break;
            }
            return zone->state;
        }
    }
    switch (zone->state) {
    case ZONE_ENTER:
    case ZONE_ENTERING:
        zone->timer = zone->steps - zone->timer;
        zone->state = ZONE_LEAVE;
        break;
    case ZONE_LEAVE:
    case ZONE_LEAVING:
        if (--zone->timer > 0) {
            zone->state = ZONE_LEAVING;
            break;
        }
        zone->state = ZONE_OUT;
        zone->timer = 0;
        break;
    case ZONE_IN:
        zone->timer = zone->steps;
        zone->state = ZONE_LEAVE;
        break;
    case ZONE_OFF:
        zone->state = ZONE_OUT;
        zone->timer = 0;
        break;
    }
    return zone->state;
}
