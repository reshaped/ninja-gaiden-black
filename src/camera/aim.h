// aim targets are enemies the camera keeps in view alongside the subject
#ifndef CAMERA_AIM_H
#define CAMERA_AIM_H

#include "camera/pose.h"
#include "character/info.h"
#include "character/query.h"
#include "math/vector.h"
#include "unit/unit.h"

// whether unit index is a solid foe with health left that hangs from nothing
inline bool unit_is_live_foe(unsigned char index)
{
    Unit *unit = &units[index];
    CharacterInfo *info = &character_infos[unit->record];
    return unit->family == UNIT_CHARACTER && info->solid == 1 &&
           info->side == SIDE_FOE && info->health_total > 0 &&
           !unit_hang_unit(unit);
}

// whether unit is an aim target: a solid foe with health left whose model
// allows it, by aim_target of the camera settings in force (camera/settings.h).
// there are no aim targets while event_entry_selected is EVENT_ENTRY_NONE
bool unit_is_aim_target(Unit *unit);
// find the first aim target among the units, or the last where backward is 1.
// it returns whether there is one, and sets *found to it or to null. found may
// be null
bool aim_target_find(Unit **found, unsigned char backward);
// turn the camera from the first aim target to the last, or back, and start
// EFFECT_TOGGLE_FLASH on the player. nothing is done with fewer than two aim
// targets, nor while a CHAR_UNAGI or a CHAR_F_UNA is in play
void aim_target_reverse(void);
// raise point vertically to the top of a VOLUME_SPLASH or VOLUME_CAMERA_FLOOR.
// include VOLUME_WATER unless the stick steers the current rig. the volume's
// local y axis must point upward. on success write the result to *to with w set
// to 1 and return 1. otherwise leave *to unchanged and return 0
int point_raise_to_volume_top(Vector *to, const Vector *point);
// minimum distance from the target toward the eye that keeps point at least 0.2
// units inside the view cone. return 0.01 if the point already fits at the
// target. only eye, target and fov matter. if with_heights is false, treat all
// three positions as level
float view_cone_fit_distance(CameraPose *pose, const Vector *point,
                             bool with_heights);

#endif
