#include <math.h>
#include <stdlib.h>
#include <string.h>
#ifdef NGB_ARM64
#include "pack_bindings.h"
#endif
#include "camera/mode.h"
#include "camera/request.h"
#include "camera/rig.h"
#include "camera/script.h"
#include "camera/settings.h"
#include "camera/subject.h"
#include "camera/view.h"
#include "character/touch.h"
#include "collision/probe.h"
#include "map/volume.h"
#include "math/angle.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "unit/part.h"
#include "unit/unit.h"

// how many spheres REQUEST_SCRIPT_TEST_SPHERE_CLEAR can name
#define REQUEST_SCRIPT_SPHERES 52

typedef bool (*RequestScriptCommandCall)(CameraRequestScript *script,
                                         unsigned int word);
typedef bool (*RequestScriptTestCall)(CameraRequestScript *script,
                                      char skipping);

bool request_script_ask_script(CameraRequestScript *script,
                               unsigned short label);
bool request_script_ask_idle(CameraRequestScript *script, unsigned int word);
bool request_script_if(CameraRequestScript *script, unsigned int word);
bool request_script_else(CameraRequestScript *script, unsigned int word);
bool request_script_end_if(CameraRequestScript *script, unsigned int word);
bool request_script_set_exit(CameraRequestScript *script,
                             unsigned short script_exit);
bool request_script_end(CameraRequestScript *script, unsigned int word);
char request_script_spheres_clear(CameraRequestScript *script, char skipping);
bool request_script_sphere_clear(CameraRequestScript *script, char skipping);
bool request_script_given_sphere_clear(CameraRequestScript *script,
                                       char skipping);
bool request_script_given_sphere_clear_any(CameraRequestScript *script,
                                           char skipping);
bool request_script_chance(CameraRequestScript *script, char skipping);
bool request_script_camera_quarter(CameraRequestScript *script, char skipping);
bool request_script_touching(CameraRequestScript *script, char skipping);
bool request_script_touched_quarter(CameraRequestScript *script, char skipping);

// round an angle within one turn to a quadrant from 0 through 3
//
// @hack link: plain inline leaves a call to angle_quarter in
// request_script_touched_quarter
__forceinline unsigned short angle_quarter(int angle)
{
    if (angle < ANGLE_TURN / 8) {
        return 0;
    }
    if (angle < 3 * (ANGLE_TURN / 8)) {
        return 1;
    }
    if (angle < 5 * (ANGLE_TURN / 8)) {
        return 2;
    }
    return angle < 7 * (ANGLE_TURN / 8) ? 3 : 0;
}

// the signed angle of (x, z) from +x toward +z. z comes first, as in atan2
inline int angle_toward(float z, float x)
{
    return (int)(atan2(z, x) * RADIANS_TO_ANGLE);
}

static inline float request_script_floor_distance(const Vector *point,
                                                  Vector *nearest)
{
    return volumes_nearest(VOLUME_CAMERA_FLOOR, point, nearest);
}

#ifdef NGB_ARM64
// the Xbox callees read the low word from their stack slot. on arm64 the
// caller must narrow the operand before making the call
template <bool (*call)(CameraRequestScript *, unsigned short)>
static bool request_script_operand(CameraRequestScript *script,
                                   unsigned int word)
{
    return call(script, (unsigned short)word);
}

// request_script_if tests the entire return byte on Xbox, including 0xfe
// from a 0xff contact. a bool call through the cast can test only bit zero
static bool request_script_spheres_test(CameraRequestScript *script,
                                        char skipping)
{
    return request_script_spheres_clear(script, skipping) != 0;
}
#endif

RequestScriptCommandCall request_script_commands[REQUEST_SCRIPT_COMMANDS] = {
#ifdef NGB_ARM64
    request_script_operand<request_script_ask_script>,
#else
    (RequestScriptCommandCall)request_script_ask_script,
#endif
    request_script_ask_idle,
    request_script_if,
    request_script_else,
    request_script_end_if,
#ifdef NGB_ARM64
    request_script_operand<request_script_set_exit>,
#else
    (RequestScriptCommandCall)request_script_set_exit,
#endif
    request_script_end,
};

RequestScriptTestCall request_script_tests[REQUEST_SCRIPT_TESTS] = {
#ifdef NGB_ARM64
    request_script_spheres_test,
#else
    (RequestScriptTestCall)request_script_spheres_clear,
#endif
    request_script_chance,
    request_script_camera_quarter,
    request_script_touching,
    request_script_touched_quarter,
    request_script_sphere_clear,
    request_script_given_sphere_clear,
    request_script_given_sphere_clear_any,
};

// the spheres of REQUEST_SCRIPT_TEST_SPHERES_CLEAR and of
// REQUEST_SCRIPT_TEST_SPHERE_CLEAR, each with its radius in w
Vector request_script_mask_spheres[REQUEST_SCRIPT_MASK_SPHERES] = {
#include "camera/request_script/request_script_mask_spheres.inc"
};
Vector request_script_spheres[REQUEST_SCRIPT_SPHERES] = {
#include "camera/request_script/request_script_spheres.inc"
};

CameraRequestScript camera_request_script;
CameraRig *camera_request_script_rig;
CameraSystem camera_system;

int request_script_start(Unit *unit, CameraRig *rig, unsigned short index)
{
#ifdef NGB_ARM64
    ModelCameraSection *section = ngb::unit_camera(&unit->file->pack);
#else
    ModelCameraSection *section = (ModelCameraSection *)pack_child_at(
        &unit->file->pack, UNIT_OWN_FILE_CAMERA);
#endif
    if (!section) {
        return 0;
    }
    camera_request_script.program = section->script_program;
    if (!camera_request_script.program) {
        return 0;
    }
    camera_request_script.pc = section->request_scripts[index];
    if (!camera_request_script.pc) {
        return 0;
    }
    camera_request_script.start = camera_request_script.pc;
    camera_request_script.depth = 0;
    camera_request_script.skip_depth = 0;
    camera_request_script.random = rand();
    memset(camera_request_script.spheres, -1,
           sizeof(camera_request_script.spheres));
    unsigned char unit_index = unit - units;
    CameraSubject *subject = &camera_system.subject;
    camera_request_script.unit = unit;
    camera_request_script_rig = rig;
    if (unit->family != UNIT_NO_FAMILY) {
        if (unit_index != subject->unit) {
            subject->replaced_unit = subject->unit;
            subject->replaced_part = subject->part;
        }
        subject->changed = 1;
        subject->unit = unit_index;
        subject->part = unit_focus_part(unit_index);
    }
    rig->followed.family = unit->family;
    rig->followed.kind = unit->kind;
    rig->followed.number = unit->number;
    rig->modes.script.exit = CAMERA_SCRIPT_EXIT_POSE;
    return 1;
}

void camera_request_script_run(Unit *unit, CameraRig *rig, unsigned short index)
{
    if (!request_script_start(unit, rig, index)) {
        return;
    }
    unsigned int word;
    unsigned short command;
    do {
        word = *camera_request_script.pc++;
        command = word >> 16;
    } while (command < REQUEST_SCRIPT_COMMANDS &&
             request_script_commands[command](&camera_request_script, word));
    // no label selected by this run or retained from a previous one
    if ((short)camera_request_script.label < 0) {
        camera_subject_reset();
    }
}

// @hack type: the operand is an unsigned short here and in
// request_script_set_exit, while the other commands take the word
bool request_script_ask_script(CameraRequestScript *script,
                               unsigned short label)
{
    if (!script->skip_depth) {
        script->label = label;
        CameraRequest request;
        request.unk_02 = 1;
        request.flags = CAMERA_REQUEST_LABEL;
        request.index = label;
        request.program = script->program;
        camera_rig_request(camera_request_script_rig->index, &request,
                           CAMERA_MODE_SCRIPT);
        if (camera_rig_is_used(camera_system.current)) {
            camera_system.rigs[camera_system.current].modes.script.unit =
                camera_request_script.unit;
        }
        return false;
    }
    return true;
}

bool request_script_ask_idle(CameraRequestScript *script, unsigned int word)
{
    if (!script->skip_depth) {
        // left unset, as CAMERA_MODE_IDLE reads none of it
        CameraRequest request;
        camera_rig_request(camera_request_script_rig->index, &request,
                           CAMERA_MODE_IDLE);
        return false;
    }
    return true;
}

bool request_script_if(CameraRequestScript *script, unsigned int word)
{
    char skipping = script->skip_depth;
    script->depth++;
    if (!request_script_tests[(unsigned short)word](script, skipping)) {
        script->skip_depth = script->depth;
    }
    return true;
}

bool request_script_else(CameraRequestScript *script, unsigned int word)
{
    if (script->skip_depth) {
        if (script->depth == script->skip_depth) {
            script->skip_depth = 0;
        }
    } else {
        script->skip_depth = script->depth;
    }
    return true;
}

bool request_script_end_if(CameraRequestScript *script, unsigned int word)
{
    if (script->skip_depth && script->depth == script->skip_depth) {
        script->skip_depth = 0;
    }
    if (!script->depth) {
        return false;
    }
    script->depth--;
    return true;
}

bool request_script_set_exit(CameraRequestScript *script,
                             unsigned short script_exit)
{
    if (script->skip_depth) {
        return true;
    }
    if (script_exit >= CAMERA_SCRIPT_EXITS) {
        return false;
    }
    camera_request_script_rig->modes.script.exit = (char)script_exit;
    return true;
}

bool request_script_end(CameraRequestScript *script, unsigned int word)
{
    script->label = REQUEST_SCRIPT_NO_LABEL;
    return false;
}

// @hack type: the function returns char although bool fits the result
char request_script_spheres_clear(CameraRequestScript *script, char skipping)
{
    unsigned char subject_unit = camera_system.subject.unit;
    char blocked = 0;
    int i = 0;
    unsigned short mask = (unsigned short)*script->pc++;
    if (skipping) {
        return true;
    }
    for (; !blocked && i < REQUEST_SCRIPT_MASK_SPHERES; mask >>= 1, i++) {
        if (mask & 1) {
            if (script->spheres[i] != REQUEST_SCRIPT_SPHERE_UNTESTED) {
                blocked = script->spheres[i];
            } else {
                Vector position;
                unit_focus_point(&position, script->unit - units);
                // @hack redundant: matrix_load_at overwrites w with 1
                position.w = 0.0F;
                matrix_stack_push();
                matrix_load_at(units[subject_unit].matrices, &position.x);
                Vector centre;
                vector_copy3(&centre, &request_script_mask_spheres[i]);
                centre.w = 1.0F;
                matrix_current_transform_point_in_place(&centre.x);
                matrix_pop(1);
                Vector nearest;
                float distance =
                    request_script_floor_distance(&centre, &nearest);
                if (distance >= 0.0F &&
                    distance < request_script_mask_spheres[i].w) {
                    blocked = 1;
                }
                if (!blocked) {
                    if (probe_segment_any_sight(&position.x, &centre.x)) {
                        blocked = 1;
                    } else {
                        centre.w = request_script_mask_spheres[i].w;
                        // @bug logic: probe_sphere_any_sight returns 0xff on
                        // contact. the other checks set blocked to 1. with
                        // 0xff, blocked ^ 1 still reads as true and the cache
                        // marks the sphere REQUEST_SCRIPT_SPHERE_UNTESTED
                        blocked = probe_sphere_any_sight(&centre.x);
                    }
                }
                script->spheres[i] = blocked;
            }
        }
    }
    char clear = blocked ^ 1;
    return clear;
}

bool request_script_sphere_clear(CameraRequestScript *script, char skipping)
{
    unsigned short number = (unsigned short)*script->pc++;
    if (skipping) {
        return true;
    }
    if (number >= REQUEST_SCRIPT_SPHERES) {
        return false;
    }
    const unsigned int offset = number * sizeof(Vector);
#define REQUEST_SCRIPT_SPHERE(off)                                             \
    (*(const Vector *)((const unsigned char *)&request_script_spheres + (off)))
    Vector position;
    unit_focus_point(&position, script->unit - units);
    matrix_stack_push();
    matrix_load_at(script->unit->matrices, &position.x);
    Vector centre;
    vector_copy3(&centre, &REQUEST_SCRIPT_SPHERE(offset));
    centre.w = 1.0F;
    matrix_current_transform_point_in_place(&centre.x);
    matrix_pop(1);
    Vector nearest;
    float distance = request_script_floor_distance(&centre, &nearest);
    if (!(distance >= 0.0F && distance < REQUEST_SCRIPT_SPHERE(offset).w)) {
        if (!probe_segment_any_sight(&position.x, &centre.x)) {
            centre.w = REQUEST_SCRIPT_SPHERE(offset).w;
            if (!probe_sphere_any_sight(&centre.x)) {
                return true;
            }
        }
    }
#undef REQUEST_SCRIPT_SPHERE
    return false;
}

bool request_script_given_sphere_clear(CameraRequestScript *script,
                                       char skipping)
{
    Vector sphere;
    const int *argument = script->pc;
    sphere.x = *(const float *)argument++;
    script->pc++;
    sphere.y = *(const float *)argument++;
    script->pc++;
    sphere.z = *(const float *)argument++;
    script->pc++;
    sphere.w = *(const float *)argument++;
    script->pc++;
    if (skipping) {
        return true;
    }
    Vector position;
    unit_focus_point(&position, script->unit - units);
    matrix_stack_push();
    matrix_load_at(script->unit->matrices, &position.x);
    Vector centre;
    vector_copy3(&centre, &sphere);
    centre.w = 1.0F;
    matrix_current_transform_point_in_place(&centre.x);
    matrix_pop(1);
    {
        Vector nearest;
        float distance = request_script_floor_distance(&centre, &nearest);
        if (!(distance >= 0.0F && distance < sphere.w)) {
            if (!probe_segment_any_sight(&position.x, &centre.x)) {
                centre.w = sphere.w;
                if (!probe_sphere_any_sight(&centre.x)) {
                    return true;
                }
            }
        }
    }
    return false;
}

bool request_script_given_sphere_clear_any(CameraRequestScript *script,
                                           char skipping)
{
    Vector sphere;
    const int *argument = script->pc;
    sphere.x = *(const float *)argument++;
    script->pc++;
    sphere.y = *(const float *)argument++;
    script->pc++;
    sphere.z = *(const float *)argument++;
    script->pc++;
    sphere.w = *(const float *)argument++;
    script->pc++;
    if (skipping) {
        return true;
    }
    Vector position;
    unit_focus_point(&position, script->unit - units);
    matrix_stack_push();
    matrix_load_at(script->unit->matrices, &position.x);
    Vector centre;
    vector_copy3(&centre, &sphere);
    centre.w = 1.0F;
    matrix_current_transform_point_in_place(&centre.x);
    matrix_pop(1);
    {
        Vector nearest;
        float distance = request_script_floor_distance(&centre, &nearest);
        if (!(distance >= 0.0F && distance < sphere.w)) {
            if (!probe_segment_any(&position.x, &centre.x)) {
                centre.w = sphere.w;
                if (!probe_sphere_any(&centre.x)) {
                    return true;
                }
            }
        }
    }
    return false;
}

bool request_script_chance(CameraRequestScript *script, char skipping)
{
    unsigned short percent = (unsigned short)*script->pc++;
    if (skipping) {
        return true;
    }
    if (percent >= 100) {
        return true;
    }
    // @hack type: the casts force an unsigned product and a 16-bit bound.
    // percent * RAND_MAX / 100 would omit both casts
    return script->random <
           (unsigned short)(percent * (unsigned int)RAND_MAX / 100);
}

// treat a shorter horizontal projection as a vertical look
#define LOOK_GROUND_LEAST 0.01F

bool request_script_camera_quarter(CameraRequestScript *script, char skipping)
{
    unsigned short quarter = (unsigned short)*script->pc++;
    if (skipping) {
        return true;
    }
    Vector look;
    look.x = camera.target.x - camera.position.x;
    look.z = camera.target.z - camera.position.z;
    look.y = 0.0F;
    matrix_push(script->unit->matrices);
    Vector facing = {0.0F, 0.0F, 1.0F, 1.0F};
    matrix_current_transform_direction_in_place(&facing.x);
    matrix_pop(1);
    // @hack redundant: y cleared, which nothing reads
    facing.y = 0.0F;
    int angle;
    // use the camera heading when the look direction is nearly vertical
    if (vector_length(&look) < LOOK_GROUND_LEAST) {
        int facing_turn_negated =
            (int)(atan2(facing.x, facing.z) * -RADIANS_TO_ANGLE);
        // @bug logic: subtracting the angle from half a turn swaps quadrants
        // 0 and 2. without wrapping, negative angles all select quadrant 0
        angle = -camera.angle_y - facing_turn_negated;
    } else {
        angle = ((int)(atan2(facing.z, facing.x) * RADIANS_TO_ANGLE) -
                 (int)(atan2(look.z, look.x) * RADIANS_TO_ANGLE)) &
                (ANGLE_TURN - 1);
    }
    return angle_quarter(angle) == quarter;
}

bool request_script_touching(CameraRequestScript *script, char skipping)
{
    unsigned short wanted = (unsigned short)*script->pc++;
    bool touches = false;
    if (skipping) {
        return true;
    }
    if (unit_touched(script->unit - units) != UNITS) {
        touches = true;
    }
    return touches == wanted;
}

bool request_script_touched_quarter(CameraRequestScript *script, char skipping)
{
    unsigned short quarter = (unsigned short)*script->pc++;
    Unit *unit = script->unit;
    Vector facing;
    if (skipping) {
        return true;
    }
    unsigned short touched = unit_touched(unit - units);
    if (touched != UNITS) {
        matrix_push(unit->matrices);
        facing.x = 0.0F;
        facing.y = 0.0F;
        facing.z = 1.0F;
        facing.w = 1.0F;
        matrix_current_transform_direction_in_place(&facing.x);
        matrix_pop(1);
        // @hack redundant: y cleared, which nothing reads
        facing.y = 0.0F;
        float *touched_position = units[touched].position;
        Vector toward;
        toward.x = touched_position[0] - unit->position[0];
        toward.z = touched_position[2] - unit->position[2];
        int toward_angle = angle_toward(toward.z, toward.x);
        int facing_angle = angle_toward(facing.z, facing.x);
        return angle_quarter((toward_angle - facing_angle) &
                             (ANGLE_TURN - 1)) == quarter;
    }
    return false;
}
