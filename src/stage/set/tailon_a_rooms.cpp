// the room nodes of STG_TLNA_02 to _07 and of _12 to _17, STG_TLNA_06's box
// node, and the proximity lighting

#include "game/play.h"
#include "game/world.h"
#include "lighting/lighting.h"
#include "lighting/node_light.h"
#include "map/file.h"
#include "map/frame.h"
#include "math/angle.h"
#include "math/box.h"
#include "math/float_quotient.h"
#include "math/matrix_stack.h"
#include "math/scalar.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/node.h"
#include "model/node_slot.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "save/saved_game.h"
#include "scene/scene.h"
#include "shadow/buffer.h"
#include "shadow/receiver.h"
#include "stage/ids.h"
#include "stage/set/room_node.h"
#include "stage/set/tailon_a.h"
#include "stage/stage.h"
#include "unit/unit.h"

#define TLNA_02_ROOM_NODES 10
#define TLNA_03_ROOM_NODES 13
#define TLNA_03_ROOMS_3_9_45_NODES 3
#define TLNA_03_ROOM_3_NODES 2 // leading nodes also shown in room 3
#define TLNA_04_ROOM_NODES 9
#define TLNA_05_ROOM_NODES 26
#define TLNA_06_ROOM_NODES 14

#define BOX_NODE_FADE_FRAMES 30

// the frames faded in, up to BOX_NODE_FADE_FRAMES
int tailon_a_06_box_node_fade;

// nothing draws tailon_a_02_room_nodes[6], the node of mesh 5
ModelNode *tailon_a_02_room_nodes[TLNA_02_ROOM_NODES];

float tailon_a_06_box_node_alpha;

ModelNode *tailon_a_04_room_nodes[TLNA_04_ROOM_NODES];

ModelNode *tailon_a_06_room_nodes[TLNA_06_ROOM_NODES];

ModelNode *tailon_a_06_box_node;

ModelNode *tailon_a_03_room_nodes[TLNA_03_ROOM_NODES];

ModelNode *tailon_a_07_room_node;

ModelNode *tailon_a_03_rooms_3_9_45_nodes[TLNA_03_ROOMS_3_9_45_NODES];

ModelNode *tailon_a_05_room_nodes[TLNA_05_ROOM_NODES];

// unit_sets holds three runs of this many sets: in use, far and then near
#define PROXIMITY_SETS 19

void tailon_a_proximity_lighting_apply(void)
{
    LightingFile *file = (LightingFile *)map_sections[MAP_SECTION_LIGHTING];
    if (!file) {
        return;
    }
    if (units[0].stage == STG_TLNB_11) {
        return;
    }
    if (scene_current != SCENE_NONE) {
        return;
    }
    float far_share =
        1.0F - saved_game.proximity_level * (1.0F / PROXIMITY_LEVEL_FULL);
    for (unsigned int i = 0; i < PROXIMITY_SETS; i++) {
        LightingSet *to = &file->unit_sets[i];
        LightingSet *far_set = &file->unit_sets[i + PROXIMITY_SETS];
        LightingSet *near_set = &file->unit_sets[i + 2 * PROXIMITY_SETS];
        to->ambient[0] =
            lerp_weighted(near_set->ambient[0], far_set->ambient[0], far_share);
        to->ambient[1] =
            lerp_weighted(near_set->ambient[1], far_set->ambient[1], far_share);
        to->ambient[2] =
            lerp_weighted(near_set->ambient[2], far_set->ambient[2], far_share);
        for (int j = 0; j < LIGHTING_SET_LIGHTS; j++) {
            to->lights[j].color[0] =
                lerp_weighted(near_set->lights[j].color[0],
                              far_set->lights[j].color[0], far_share);
            to->lights[j].color[1] =
                lerp_weighted(near_set->lights[j].color[1],
                              far_set->lights[j].color[1], far_share);
            to->lights[j].color[2] =
                lerp_weighted(near_set->lights[j].color[2],
                              far_set->lights[j].color[2], far_share);
            to->lights[j].tilt = far_set->lights[j].tilt;
            to->lights[j].turn = far_set->lights[j].turn;
        }
    }
}

void tailon_a_03_room_nodes_start(Stage *stage)
{
    node_slot_take(stage->model, &tailon_a_03_room_nodes[0], 0x1f);
    node_slot_take(stage->model, &tailon_a_03_room_nodes[1], 0x1f);
    node_slot_take(stage->model, &tailon_a_03_room_nodes[2], 5);
    node_slot_take(stage->model, &tailon_a_03_room_nodes[3], 0x1f);
    node_slot_take(stage->model, &tailon_a_03_room_nodes[4], 0x20);
    node_slot_take(stage->model, &tailon_a_03_room_nodes[5], 0x20);
    node_slot_take(stage->model, &tailon_a_03_room_nodes[6], 0x16);
    node_slot_take(stage->model, &tailon_a_03_rooms_3_9_45_nodes[0], 4);
    node_slot_take(stage->model, &tailon_a_03_rooms_3_9_45_nodes[1], 0xa);
    node_slot_take(stage->model, &tailon_a_03_rooms_3_9_45_nodes[2], 0x11);
    node_slot_take(stage->model, &tailon_a_03_room_nodes[7], 1);
    node_slot_take(stage->model, &tailon_a_03_room_nodes[8], 6);
    node_slot_take(stage->model, &tailon_a_03_room_nodes[9], 7);
    node_slot_take(stage->model, &tailon_a_03_room_nodes[10], 8);
    node_slot_take(stage->model, &tailon_a_03_room_nodes[11], 9);
    node_slot_take(stage->model, &tailon_a_03_room_nodes[12], 0x34);
}

// @hack link: this folded copy keeps both calls in tailon_a_start. its body
// could just call tailon_a_03_room_nodes_start
void tailon_a_13_room_nodes_start(Stage *stage)
{
    node_slot_take(stage->model, &tailon_a_03_room_nodes[0], 0x1f);
    node_slot_take(stage->model, &tailon_a_03_room_nodes[1], 0x1f);
    node_slot_take(stage->model, &tailon_a_03_room_nodes[2], 5);
    node_slot_take(stage->model, &tailon_a_03_room_nodes[3], 0x1f);
    node_slot_take(stage->model, &tailon_a_03_room_nodes[4], 0x20);
    node_slot_take(stage->model, &tailon_a_03_room_nodes[5], 0x20);
    node_slot_take(stage->model, &tailon_a_03_room_nodes[6], 0x16);
    node_slot_take(stage->model, &tailon_a_03_rooms_3_9_45_nodes[0], 4);
    node_slot_take(stage->model, &tailon_a_03_rooms_3_9_45_nodes[1], 0xa);
    node_slot_take(stage->model, &tailon_a_03_rooms_3_9_45_nodes[2], 0x11);
    node_slot_take(stage->model, &tailon_a_03_room_nodes[7], 1);
    node_slot_take(stage->model, &tailon_a_03_room_nodes[8], 6);
    node_slot_take(stage->model, &tailon_a_03_room_nodes[9], 7);
    node_slot_take(stage->model, &tailon_a_03_room_nodes[10], 8);
    node_slot_take(stage->model, &tailon_a_03_room_nodes[11], 9);
    node_slot_take(stage->model, &tailon_a_03_room_nodes[12], 0x34);
}

void tailon_a_03_room_nodes_draw(Stage *stage)
{
    unsigned char room = units[0].room;
    if (room == 8 || room == 53 || room == 61) {
        matrix_stack_push();
        matrix_load(&map_frames[map_frame_current].to_world);
        matrix_translate_xyz(145.8804F, 5.004F, -13.7569F);
        matrix_rotate_y(0xe570);
        // @bug memory: a failed allocation leaves a null node here. if the
        // matrix pool fills, node_mesh_queue dereferences a null matrix
        //
        // @hack link: expanding room_node_queue here and below keeps the first
        // matrix_pool_add call out of line
        tailon_a_03_room_nodes[0]->matrix = matrix_pool_add(&matrix_current);
        tailon_a_03_room_nodes[0]->alpha = 1.0F;
        if (!world_paused) {
            stage_node_light(stage, tailon_a_03_room_nodes[0]);
        }
        node_mesh_queue(stage->model, tailon_a_03_room_nodes[0],
                        DRAW_GROUP_FRAME);
        matrix_load(&map_frames[map_frame_current].to_world);
        matrix_translate_xyz(151.25F, 5.004F, -9.6957F);
        matrix_rotate_y(0xe570);
        tailon_a_03_room_nodes[1]->matrix = matrix_pool_add(&matrix_current);
        tailon_a_03_room_nodes[1]->alpha = 1.0F;
        if (!world_paused) {
            stage_node_light(stage, tailon_a_03_room_nodes[1]);
        }
        node_mesh_queue(stage->model, tailon_a_03_room_nodes[1],
                        DRAW_GROUP_FRAME);
        // @hack redundant: to_world loaded only to copy it into the pool
        matrix_load(&map_frames[map_frame_current].to_world);
        tailon_a_03_room_nodes[2]->matrix = matrix_pool_add(&matrix_current);
        tailon_a_03_room_nodes[2]->alpha = 1.0F;
        if (!world_paused) {
            stage_node_light(stage, tailon_a_03_room_nodes[2]);
        }
        node_mesh_queue(stage->model, tailon_a_03_room_nodes[2],
                        DRAW_GROUP_FRAME);
        matrix_load(&map_frames[map_frame_current].to_world);
        matrix_translate_xyz(158.7607F, 9.564F, -12.7433F);
        matrix_rotate_y(0xe570);
        tailon_a_03_room_nodes[3]->matrix = matrix_pool_add(&matrix_current);
        tailon_a_03_room_nodes[3]->alpha = 1.0F;
        if (!world_paused) {
            stage_node_light(stage, tailon_a_03_room_nodes[3]);
        }
        node_mesh_queue(stage->model, tailon_a_03_room_nodes[3],
                        DRAW_GROUP_FRAME);
        matrix_load(&map_frames[map_frame_current].to_world);
        matrix_translate_xyz(157.7513F, 11.384F, -18.1584F);
        matrix_rotate_y(0x4d22);
        tailon_a_03_room_nodes[4]->matrix = matrix_pool_add(&matrix_current);
        tailon_a_03_room_nodes[4]->alpha = 1.0F;
        if (!world_paused) {
            stage_node_light(stage, tailon_a_03_room_nodes[4]);
        }
        node_mesh_queue(stage->model, tailon_a_03_room_nodes[4],
                        DRAW_GROUP_FRAME);
        matrix_load(&map_frames[map_frame_current].to_world);
        matrix_translate_xyz(154.1946F, 11.384F, -14.0001F);
        matrix_rotate_y(0x4d22);
        tailon_a_03_room_nodes[5]->matrix = matrix_pool_add(&matrix_current);
        tailon_a_03_room_nodes[5]->alpha = 1.0F;
        if (!world_paused) {
            stage_node_light(stage, tailon_a_03_room_nodes[5]);
        }
        node_mesh_queue(stage->model, tailon_a_03_room_nodes[5],
                        DRAW_GROUP_FRAME);
        matrix_pop(1);
    } else if (room == 29) {
        // @hack redundant: push, load and pop around a pool add. to_world could
        // go straight into the pool
        matrix_stack_push();
        matrix_load(&map_frames[map_frame_current].to_world);
        tailon_a_03_room_nodes[6]->matrix = matrix_pool_add(&matrix_current);
        tailon_a_03_room_nodes[6]->alpha = 1.0F;
        if (!world_paused) {
            stage_node_light(stage, tailon_a_03_room_nodes[6]);
        }
        node_mesh_queue(stage->model, tailon_a_03_room_nodes[6],
                        DRAW_GROUP_FRAME);
        matrix_pop(1);
    }
    if (room == 28 || room == 32) {
        matrix_stack_push();
        for (unsigned int i = 6; i < TLNA_03_ROOM_NODES; i++) {
            matrix_load(&map_frames[map_frame_current].to_world);
            tailon_a_03_room_nodes[i]->matrix =
                matrix_pool_add(&matrix_current);
            tailon_a_03_room_nodes[i]->alpha = 1.0F;
            if (!world_paused) {
                stage_node_light(stage, tailon_a_03_room_nodes[i]);
            }
            node_mesh_queue(stage->model, tailon_a_03_room_nodes[i],
                            DRAW_GROUP_FRAME);
        }
        matrix_pop(1);
    }
}

void tailon_a_06_box_node_start(Stage *stage)
{
    node_slot_take(stage->model, &tailon_a_06_box_node, 0x19);
    tailon_a_06_box_node_alpha = 0.0F;
    tailon_a_06_box_node_fade = 0;
}

void tailon_a_06_box_node_draw(Stage *stage)
{
    int inside = 0;
    // in the map frame. a negative size ends them
    TurnedBox boxes[4] = {
        {{52.5F, -0.03F, -53.98F},
         {59.06F, 19.14F, 54.26F},
         {0.0F, 0.0F, 0.0F}},
        {{28.36F, 0.03F, -46.57F},
         {28.17F, 12.02F, 19.09F},
         {0.0F, 0.0F, 0.0F}},
        {{51.19F, -0.1F, -34.75F},
         {10.54F, 4.41F, 8.16F},
         {0.0F, 320.82F, 0.0F}},
        {{0.0F, 0.0F, 0.0F}, {-1.0F, -1.0F, -1.0F}, {0.0F, 0.0F, 0.0F}},
    };
    Vector in_frame;
    Vector turned;
    Vector offset;
    const float *from = units[0].position;
    point_transform_inline(&in_frame.x, from,
                           &map_frames[map_frame_current].from_world);
    TurnedBox *box = boxes;
    while (box->size[0] >= 0.0F) {
        Vector size;
        size.x = box->size[0];
        size.y = box->size[1];
        size.z = box->size[2];
        offset.x = in_frame.x - box->corner[0];
        offset.y = in_frame.y - box->corner[1];
        offset.z = in_frame.z - box->corner[2];
        // @hack redundant: a w that matrix_transform_direction never reads
        offset.w = 1.0F;
        matrix_push_base();
        matrix_rotate_y(angle_from_degrees(box->angles[1]));
        matrix_rotate_x(angle_from_degrees(box->angles[0]));
        matrix_rotate_z(angle_from_degrees(box->angles[2]));
        matrix_invert_rigid();
        matrix_transform_direction(&matrix_current, &turned.x, &offset.x);
        matrix_pop(1);
        // @bug logic: the upper bounds test the offset before its turn into the
        // box, and the lower bounds after it. only the third box is turned
        if (!(offset.x > size.x || turned.x < 0.0F || offset.y > size.y ||
              turned.y < 0.0F || offset.z > size.z || turned.z < 0.0F)) {
            inside = 1;
            break;
        }
        box++;
    }
    if (!world_paused) {
        if (inside) {
            if (tailon_a_06_box_node_fade < BOX_NODE_FADE_FRAMES) {
                tailon_a_06_box_node_fade++;
            }
        } else if (tailon_a_06_box_node_fade) {
            tailon_a_06_box_node_fade--;
        }
        tailon_a_06_box_node_alpha = FLOAT_QUOTIENT(
            tailon_a_06_box_node_fade, (float)BOX_NODE_FADE_FRAMES);
    }
    // @bug logic: nothing is drawn outside the boxes, so no fade out shows
    if (inside) {
        // @hack redundant: to_world goes through push, load and pop. a direct
        // pool copy leaves the matrix stack alone
        matrix_stack_push();
        matrix_load(&map_frames[map_frame_current].to_world);
        // @bug memory: a failed allocation leaves a null node here. if the
        // matrix pool fills, node_mesh_queue dereferences a null matrix
        tailon_a_06_box_node->matrix = matrix_pool_add(&matrix_current);
        tailon_a_06_box_node->alpha = tailon_a_06_box_node_alpha;
        if (!world_paused) {
            stage_node_light(stage, tailon_a_06_box_node);
        }
        node_mesh_queue(stage->model, tailon_a_06_box_node, DRAW_GROUP_FRAME);
        matrix_pop(1);
    }
}

void tailon_a_03_rooms_3_9_45_nodes_draw(Stage *stage)
{
    unsigned char room = units[0].room;
    if (room == 9 || room == 45) {
        // @hack redundant: push, load and pop route to_world through the
        // current matrix. the pool could copy to_world directly
        matrix_stack_push();
        for (unsigned int i = 0; i < TLNA_03_ROOMS_3_9_45_NODES; i++) {
            ModelNode *node = tailon_a_03_rooms_3_9_45_nodes[i];
            matrix_load(&map_frames[map_frame_current].to_world);
            room_node_queue(stage, &node);
        }
        matrix_pop(1);
    } else if (room == 3) {
        matrix_stack_push();
        for (unsigned int i = 0; i < TLNA_03_ROOM_3_NODES; i++) {
            ModelNode *node = tailon_a_03_rooms_3_9_45_nodes[i];
            matrix_load(&map_frames[map_frame_current].to_world);
            room_node_queue(stage, &node);
        }
        matrix_pop(1);
    }
}

void tailon_a_02_room_nodes_start(Stage *stage)
{
    node_slot_take(stage->model, &tailon_a_02_room_nodes[0], 2);
    node_slot_take(stage->model, &tailon_a_02_room_nodes[1], 4);
    node_slot_take(stage->model, &tailon_a_02_room_nodes[2], 0x12);
    node_slot_take(stage->model, &tailon_a_02_room_nodes[3], 3);
    node_slot_take(stage->model, &tailon_a_02_room_nodes[4], 4);
    node_slot_take(stage->model, &tailon_a_02_room_nodes[5], 0x15);
    node_slot_take(stage->model, &tailon_a_02_room_nodes[6], 5);
    node_slot_take(stage->model, &tailon_a_02_room_nodes[7], 0x16);
    node_slot_take(stage->model, &tailon_a_02_room_nodes[8], 0x17);
    node_slot_take(stage->model, &tailon_a_02_room_nodes[9], 0xb);
}

// @hack link: calling tailon_a_02_room_nodes_start could replace this folded
// copy, but the copy keeps both calls in tailon_a_start
void tailon_a_12_room_nodes_start(Stage *stage)
{
    node_slot_take(stage->model, &tailon_a_02_room_nodes[0], 2);
    node_slot_take(stage->model, &tailon_a_02_room_nodes[1], 4);
    node_slot_take(stage->model, &tailon_a_02_room_nodes[2], 0x12);
    node_slot_take(stage->model, &tailon_a_02_room_nodes[3], 3);
    node_slot_take(stage->model, &tailon_a_02_room_nodes[4], 4);
    node_slot_take(stage->model, &tailon_a_02_room_nodes[5], 0x15);
    node_slot_take(stage->model, &tailon_a_02_room_nodes[6], 5);
    node_slot_take(stage->model, &tailon_a_02_room_nodes[7], 0x16);
    node_slot_take(stage->model, &tailon_a_02_room_nodes[8], 0x17);
    node_slot_take(stage->model, &tailon_a_02_room_nodes[9], 0xb);
}

void tailon_a_02_room_nodes_draw(Stage *stage)
{
    unsigned char room = units[0].room;
    // @hack redundant: a direct pool copy of to_world needs none of the push,
    // load and pop here
    matrix_stack_push();
    if (room == 61 || room == 58 || room == 59) {
        matrix_load(&map_frames[map_frame_current].to_world);
        room_node_queue(stage, &tailon_a_02_room_nodes[0]);
    }
    if (room == 53 || room == 61 || room == 2) {
        matrix_load(&map_frames[map_frame_current].to_world);
        room_node_queue(stage, &tailon_a_02_room_nodes[2]);
    }
    if (room == 58 || room == 59 || room == 2) {
        matrix_load(&map_frames[map_frame_current].to_world);
        room_node_queue(stage, &tailon_a_02_room_nodes[3]);
    }
    if (room == 53 || room == 57 || room == 61 || room == 2) {
        matrix_load(&map_frames[map_frame_current].to_world);
        room_node_queue(stage, &tailon_a_02_room_nodes[4]);
    }
    // in room 61 node 1 takes only the focus shadow. node 4 draws the mesh
    if (room == 61) {
        matrix_load(&map_frames[map_frame_current].to_world);
        // @bug memory: a failed allocation leaves a null node here. if the
        // matrix pool fills, shadow_receiver_queue dereferences a null matrix
        tailon_a_02_room_nodes[1]->matrix = matrix_pool_add(&matrix_current);
        tailon_a_02_room_nodes[1]->alpha = 1.0F;
        if (shadow_load_level < 0) {
            shadow_receiver_queue(tailon_a_02_room_nodes[1], stage->model, 1,
                                  SHADOW_BUFFER_FOCUS);
        }
    }
    if (room == 61 || room == 53 || room == 57 || room == 58 || room == 59 ||
        room == 2) {
        matrix_load(&map_frames[map_frame_current].to_world);
        room_node_queue(stage, &tailon_a_02_room_nodes[5]);
        room_node_queue(stage, &tailon_a_02_room_nodes[7]);
    }
    if (room == 58 || room == 59) {
        matrix_load(&map_frames[map_frame_current].to_world);
        room_node_queue(stage, &tailon_a_02_room_nodes[9]);
    }
    matrix_load(&map_frames[map_frame_current].to_world);
    room_node_queue(stage, &tailon_a_02_room_nodes[8]);
    matrix_pop(1);
}

void tailon_a_07_room_node_start(Stage *stage)
{
    node_slot_take(stage->model, &tailon_a_07_room_node, 4);
}

// @hack link: folded copy, so tailon_a_start keeps both calls. one line calling
// tailon_a_07_room_node_start could replace the body
void tailon_a_17_room_node_start(Stage *stage)
{
    node_slot_take(stage->model, &tailon_a_07_room_node, 4);
}

void tailon_a_07_room_node_draw(Stage *stage)
{
    unsigned char room = units[0].room;
    // @hack redundant: the matrix stack work (push, load and pop) disappears if
    // the pool copies to_world directly
    matrix_stack_push();
    if (room == 1) {
        matrix_load(&map_frames[map_frame_current].to_world);
        room_node_queue(stage, &tailon_a_07_room_node);
    }
    matrix_pop(1);
}

void tailon_a_05_room_nodes_start(Stage *stage)
{
    node_slot_take(stage->model, &tailon_a_05_room_nodes[0], 0);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[1], 6);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[2], 7);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[3], 8);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[4], 9);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[5], 0xa);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[6], 0xb);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[7], 0x13);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[8], 0x14);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[9], 2);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[10], 1);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[11], 5);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[12], 0xc);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[13], 0xd);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[14], 0xe);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[15], 0xf);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[16], 0x12);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[17], 0x18);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[18], 0x19);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[19], 0x1b);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[20], 3);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[21], 4);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[22], 0x10);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[23], 0x11);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[24], 0x15);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[25], 0x28);
}

// @hack link: this folded copy keeps both calls in tailon_a_start. its body
// could just call tailon_a_05_room_nodes_start
void tailon_a_15_room_nodes_start(Stage *stage)
{
    node_slot_take(stage->model, &tailon_a_05_room_nodes[0], 0);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[1], 6);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[2], 7);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[3], 8);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[4], 9);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[5], 0xa);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[6], 0xb);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[7], 0x13);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[8], 0x14);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[9], 2);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[10], 1);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[11], 5);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[12], 0xc);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[13], 0xd);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[14], 0xe);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[15], 0xf);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[16], 0x12);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[17], 0x18);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[18], 0x19);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[19], 0x1b);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[20], 3);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[21], 4);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[22], 0x10);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[23], 0x11);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[24], 0x15);
    node_slot_take(stage->model, &tailon_a_05_room_nodes[25], 0x28);
}

void tailon_a_05_room_nodes_draw(Stage *stage)
{
    unsigned char room = units[0].room;
    // @hack redundant: push, load and pop here. copying to_world into the pool
    // directly skips all three
    matrix_stack_push();
    if (room == 65 || room == 67 || room == 83) {
        matrix_load(&map_frames[map_frame_current].to_world);
        room_node_queue(stage, &tailon_a_05_room_nodes[0]);
    }
    if (room == 67 || room == 83) {
        matrix_load(&map_frames[map_frame_current].to_world);
        for (unsigned int i = 1; i < 8; i++) {
            room_node_queue(stage, &tailon_a_05_room_nodes[i]);
        }
    }
    if (room == 4 || room == 64 || room == 65 || room == 82) {
        matrix_load(&map_frames[map_frame_current].to_world);
        for (unsigned int i = 8; i < 10; i++) {
            room_node_queue(stage, &tailon_a_05_room_nodes[i]);
        }
    }
    if (room == 4 || room == 63 || room == 67 || room == 83 || room == 78 ||
        room == 82) {
        matrix_load(&map_frames[map_frame_current].to_world);
        for (unsigned int i = 10; i < 17; i++) {
            room_node_queue(stage, &tailon_a_05_room_nodes[i]);
        }
    }
    if (room == 4 || room == 5 || room == 63 || room == 83 || room == 78 ||
        room == 82) {
        matrix_load(&map_frames[map_frame_current].to_world);
        for (unsigned int i = 17; i < 19; i++) {
            room_node_queue(stage, &tailon_a_05_room_nodes[i]);
        }
    }
    if (room == 5 || room == 83 || room == 82) {
        matrix_load(&map_frames[map_frame_current].to_world);
        room_node_queue(stage, &tailon_a_05_room_nodes[19]);
    }
    if (room == 4 || room == 5 || room == 64 || room == 65 || room == 66 ||
        room == 78 || room == 83 || room == 82) {
        matrix_load(&map_frames[map_frame_current].to_world);
        for (unsigned int i = 20; i < 25; i++) {
            room_node_queue(stage, &tailon_a_05_room_nodes[i]);
        }
    }
    if (room == 5) {
        matrix_load(&map_frames[map_frame_current].to_world);
        room_node_queue(stage, &tailon_a_05_room_nodes[25]);
    }
    matrix_pop(1);
}

void tailon_a_06_room_nodes_start(Stage *stage)
{
    node_slot_take(stage->model, &tailon_a_06_room_nodes[0], 1);
    node_slot_take(stage->model, &tailon_a_06_room_nodes[1], 2);
    node_slot_take(stage->model, &tailon_a_06_room_nodes[2], 3);
    node_slot_take(stage->model, &tailon_a_06_room_nodes[3], 4);
    node_slot_take(stage->model, &tailon_a_06_room_nodes[4], 0xf);
    node_slot_take(stage->model, &tailon_a_06_room_nodes[5], 9);
    node_slot_take(stage->model, &tailon_a_06_room_nodes[6], 7);
    node_slot_take(stage->model, &tailon_a_06_room_nodes[7], 8);
    node_slot_take(stage->model, &tailon_a_06_room_nodes[8], 0xb);
    node_slot_take(stage->model, &tailon_a_06_room_nodes[9], 0xa);
    node_slot_take(stage->model, &tailon_a_06_room_nodes[10], 5);
    node_slot_take(stage->model, &tailon_a_06_room_nodes[11], 0xd);
    node_slot_take(stage->model, &tailon_a_06_room_nodes[12], 0xe);
    node_slot_take(stage->model, &tailon_a_06_room_nodes[13], 0xc);
}

// @hack link: a folded copy, not a call to tailon_a_06_room_nodes_start. this
// keeps both calls in tailon_a_start
void tailon_a_16_room_nodes_start(Stage *stage)
{
    node_slot_take(stage->model, &tailon_a_06_room_nodes[0], 1);
    node_slot_take(stage->model, &tailon_a_06_room_nodes[1], 2);
    node_slot_take(stage->model, &tailon_a_06_room_nodes[2], 3);
    node_slot_take(stage->model, &tailon_a_06_room_nodes[3], 4);
    node_slot_take(stage->model, &tailon_a_06_room_nodes[4], 0xf);
    node_slot_take(stage->model, &tailon_a_06_room_nodes[5], 9);
    node_slot_take(stage->model, &tailon_a_06_room_nodes[6], 7);
    node_slot_take(stage->model, &tailon_a_06_room_nodes[7], 8);
    node_slot_take(stage->model, &tailon_a_06_room_nodes[8], 0xb);
    node_slot_take(stage->model, &tailon_a_06_room_nodes[9], 0xa);
    node_slot_take(stage->model, &tailon_a_06_room_nodes[10], 5);
    node_slot_take(stage->model, &tailon_a_06_room_nodes[11], 0xd);
    node_slot_take(stage->model, &tailon_a_06_room_nodes[12], 0xe);
    node_slot_take(stage->model, &tailon_a_06_room_nodes[13], 0xc);
}

void tailon_a_06_room_nodes_draw(Stage *stage)
{
    unsigned char room = units[0].room;
    // @hack redundant: push, load and pop carry to_world to the pool. a direct
    // copy skips the stack
    matrix_stack_push();
    if (room == 24 || room == 26 || room == 70 || room == 76) {
        matrix_load(&map_frames[map_frame_current].to_world);
        for (unsigned int i = 0; i < 3; i++) {
            room_node_queue(stage, &tailon_a_06_room_nodes[i]);
        }
    }
    if (room == 6 || room == 70 || room == 26 || room == 24) {
        matrix_load(&map_frames[map_frame_current].to_world);
        for (unsigned int i = 3; i < 5; i++) {
            room_node_queue(stage, &tailon_a_06_room_nodes[i]);
        }
    }
    if (room == 6 || room == 70 || room == 26 || room == 24 || room == 76) {
        matrix_load(&map_frames[map_frame_current].to_world);
        room_node_queue(stage, &tailon_a_06_room_nodes[5]);
    }
    if (room == 6 || room == 70 || room == 26) {
        matrix_load(&map_frames[map_frame_current].to_world);
        room_node_queue(stage, &tailon_a_06_room_nodes[6]);
    }
    if (room == 6 || room == 70 || room == 71) {
        matrix_load(&map_frames[map_frame_current].to_world);
        for (unsigned int i = 7; i < 11; i++) {
            room_node_queue(stage, &tailon_a_06_room_nodes[i]);
        }
    }
    if (room == 6 || room == 22 || room == 23 || room == 24 || room == 26 ||
        room == 76) {
        matrix_load(&map_frames[map_frame_current].to_world);
        room_node_queue(stage, &tailon_a_06_room_nodes[11]);
    }
    if (room == 23 || room == 24 || room == 26 || room == 76) {
        matrix_load(&map_frames[map_frame_current].to_world);
        for (unsigned int i = 12; i < TLNA_06_ROOM_NODES; i++) {
            room_node_queue(stage, &tailon_a_06_room_nodes[i]);
        }
    }
    matrix_pop(1);
}

void tailon_a_04_room_nodes_start(Stage *stage)
{
    node_slot_take(stage->model, &tailon_a_04_room_nodes[0], 2);
    node_slot_take(stage->model, &tailon_a_04_room_nodes[1], 0xe);
    node_slot_take(stage->model, &tailon_a_04_room_nodes[2], 0xc);
    node_slot_take(stage->model, &tailon_a_04_room_nodes[3], 4);
    node_slot_take(stage->model, &tailon_a_04_room_nodes[4], 5);
    node_slot_take(stage->model, &tailon_a_04_room_nodes[5], 6);
    node_slot_take(stage->model, &tailon_a_04_room_nodes[6], 8);
    node_slot_take(stage->model, &tailon_a_04_room_nodes[7], 9);
    node_slot_take(stage->model, &tailon_a_04_room_nodes[8], 3);
}

// @hack link: folded copy of tailon_a_04_room_nodes_start, written out so
// tailon_a_start keeps both calls. a direct call is the alternative
void tailon_a_14_room_nodes_start(Stage *stage)
{
    node_slot_take(stage->model, &tailon_a_04_room_nodes[0], 2);
    node_slot_take(stage->model, &tailon_a_04_room_nodes[1], 0xe);
    node_slot_take(stage->model, &tailon_a_04_room_nodes[2], 0xc);
    node_slot_take(stage->model, &tailon_a_04_room_nodes[3], 4);
    node_slot_take(stage->model, &tailon_a_04_room_nodes[4], 5);
    node_slot_take(stage->model, &tailon_a_04_room_nodes[5], 6);
    node_slot_take(stage->model, &tailon_a_04_room_nodes[6], 8);
    node_slot_take(stage->model, &tailon_a_04_room_nodes[7], 9);
    node_slot_take(stage->model, &tailon_a_04_room_nodes[8], 3);
}

void tailon_a_04_room_nodes_draw(Stage *stage)
{
    unsigned char room = units[0].room;
    // @hack redundant: to_world could reach the pool without push, load and pop
    matrix_stack_push();
    if (room == 85 || room == 5) {
        matrix_load(&map_frames[map_frame_current].to_world);
        for (unsigned int i = 0; i < 3; i++) {
            room_node_queue(stage, &tailon_a_04_room_nodes[i]);
        }
    }
    if (room == 78 || room == 79 || room == 80 || room == 84 || room == 85 ||
        room == 5) {
        matrix_load(&map_frames[map_frame_current].to_world);
        room_node_queue(stage, &tailon_a_04_room_nodes[3]);
    }
    if (room == 77 || room == 79 || room == 85) {
        matrix_load(&map_frames[map_frame_current].to_world);
        for (unsigned int i = 4; i < 6; i++) {
            room_node_queue(stage, &tailon_a_04_room_nodes[i]);
        }
    }
    if (room == 4 || room == 5 || room == 77 || room == 78 || room == 80 ||
        room == 84) {
        matrix_load(&map_frames[map_frame_current].to_world);
        for (unsigned int i = 6; i < 8; i++) {
            room_node_queue(stage, &tailon_a_04_room_nodes[i]);
        }
    }
    if (room == 77 || room == 79 || room == 84 || room == 85 || room == 5) {
        matrix_load(&map_frames[map_frame_current].to_world);
        room_node_queue(stage, &tailon_a_04_room_nodes[8]);
    }
    matrix_pop(1);
}
