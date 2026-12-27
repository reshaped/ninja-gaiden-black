#include <math.h>
#include "lighting/lighting.h"
#include "lighting/node_light.h"
#include "map/frame.h"
#include "math/angle.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/mesh.h"
#include "scene/scene.h"
#include "stage/dispatch.h"

struct Vector light_view_direction;

int mesh_is_lit(ModelFile *file, int index)
{
    Mesh *mesh = model_file_mesh(file, index);
    unsigned int count = mesh->runs->count;
    const VertexRun *run = mesh->runs->runs;
    for (unsigned int i = 0; i < count; run++, i++) {
        if ((run->vertex_shader & D3DFVF_NORMAL) &&
            (run->vertex_shader & D3DFVF_DIFFUSE)) {
            return 0;
        }
    }
    return 1;
}

int unit_light_rule_allows(unsigned char unit, int stage_id, int mesh)
{
    unsigned short key = unit_light_rule_key[unit];
    int section = LIGHT_RULE_NO_SECTION;
    int done = 0;
    unsigned short id = unit_light_rule_id[unit];
    int result = 1;
    int listed = 0;
    if (id != stage_id_count()) {
        const unsigned short *rule = unit_light_rules[unit];
        if (key != mesh && rule) {
            while (*rule != LIGHT_RULE_END) {
                switch (*rule) {
                case LIGHT_RULE_ONLY:
                    if (section == LIGHT_RULE_NO_SECTION) {
                        if (rule[1] == key) {
                            section = LIGHT_RULE_ONLY;
                        }
                    } else {
                        done = 1;
                    }
                    break;
                case LIGHT_RULE_EXCEPT:
                    if (section == LIGHT_RULE_NO_SECTION) {
                        if (rule[1] == key) {
                            section = LIGHT_RULE_EXCEPT;
                        }
                    } else {
                        done = 1;
                    }
                    break;
                case LIGHT_RULE_NEVER:
                    if (rule[1] == mesh) {
                        result = 0;
                        done = 1;
                    }
                    break;
                default:
                    if (section == LIGHT_RULE_ONLY) {
                        if (*rule == stage_id && rule[1] == mesh) {
                            done = 1;
                            listed = 1;
                        }
                    } else if (*rule == stage_id && rule[1] == mesh) {
                        result = 0;
                        done = 1;
                    }
                    break;
                }
                rule += 2;
                if (done) {
                    break;
                }
            }
            if (section == LIGHT_RULE_ONLY && !listed) {
                return 0;
            }
        }
    }
    return result;
}

void lighting_load(LightingFile *file)
{
    lighting_saved = lighting;
    if (!file) {
        return;
    }
    lighting.current = *file->sets;
    lighting.unit_current = *file->unit_sets;
    lighting.move_number = LIGHTING_NO_MOVE;
    lighting.reached = 0;
    lighting.move_steps = 0;
    lighting.move_left = 0;
    lighting.move_from_kept = 0;
    lighting.move_from_other_map = 0;
    scene_lighting_loaded = 1;
}

void light_view_direction_set(int tilt, int turn)
{
    // light_tilt and light_turn are the angles of a DirectionalLight that
    // shines the way tilt and turn give. level_radians is that way's angle, 0
    // along +z and growing toward +x
    const int &light_tilt = tilt & (ANGLE_TURN - 1);
    const int &light_turn = (turn + ANGLE_QUARTER_TURN) & (ANGLE_TURN - 1);
    float level_radians = angle_radians(light_turn - ANGLE_HALF_TURN);
    float tilt_radians = angle_radians(light_tilt);
    float cos_tilt = cos(tilt_radians);
    light_view_direction.x = sin(level_radians) * cos_tilt;
    light_view_direction.y = -sin(tilt_radians);
    light_view_direction.z = cos(level_radians) * cos_tilt;
    vector_normalize(&light_view_direction, &light_view_direction);
    matrix_transform_direction(&map_frames[map_frame_current].to_world,
                               &light_view_direction.x,
                               &light_view_direction.x);
}
