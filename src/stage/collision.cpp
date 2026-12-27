// stage pieces' collision, placed in the world as each comes into use

#include "collision/edge.h"
#include "collision/mesh.h"
#include "collision/stage.h"
#include "math/box.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "stage/collision.h"
#include "stage/piece.h"
#include "stage/stage.h"

void stage_collision_reset(unsigned char index)
{
    StageCollision *stage_collision = stages[index].collision;
    if (!stage_collision) {
        return;
    }
    for (int i = 0; i < STAGE_EDGES; i++) {
        stage_collision->edges[i].used = 0;
    }
    for (int i = 0; i < stages[index].count; i++) {
        stage_collision->pieces[i].placed = 0;
        stage_collision->pieces[i].edge_first = EDGE_NONE;
        stage_collision->pieces[i].edge_end = EDGE_NONE;
    }
}

void stage_collision_place(unsigned char index)
{
    Vector corners[8];
    if (!stages[index].used) {
        return;
    }
    // @bug memory: a model with no trailing block leaves stage_collision null.
    // the loop dereferences it
    StageCollision *stage_collision = stages[index].collision;
    for (int i = 0; i < stages[index].count; i++) {
        StagePiece *piece = &stages[index].pieces[i];
        PieceCollision *collision = &stage_collision->pieces[i];
        // @hack spelling: placed ^ used can shrink to !collision->placed
        if ((collision->placed ^ piece->used) && piece->used) {
            collision->placed = 1;
            // @hack spelling: mesh->box is copied and tested through box, as 0
            // != box, rather than read under the test of mesh
            AxisBox *box = 0;
            AxisBox mesh_box;
            CollisionMesh *mesh =
                model_collision_mesh(stages[index].model, piece->mesh);
            if (mesh) {
                mesh_box = mesh->box;
                box = &mesh_box;
            }
            if (0 != box) {
                point_set(&corners[0], box->corner.x, box->corner.y,
                          box->corner.z);
                point_set(&corners[1], box->corner.x + box->size.x,
                          box->corner.y, box->corner.z);
                point_set(&corners[2], box->corner.x,
                          box->corner.y + box->size.y, box->corner.z);
                point_set(&corners[3], box->corner.x, box->corner.y,
                          box->corner.z + box->size.z);
                point_set(&corners[4], box->corner.x + box->size.x,
                          box->corner.y + box->size.y, box->corner.z);
                point_set(&corners[5], box->corner.x,
                          box->corner.y + box->size.y,
                          box->corner.z + box->size.z);
                point_set(&corners[6], box->corner.x + box->size.x,
                          box->corner.y, box->corner.z + box->size.z);
                point_set(&corners[7], box->corner.x + box->size.x,
                          box->corner.y + box->size.y,
                          box->corner.z + box->size.z);
            } else {
                // @bug uninitialized: corners[7] isn't set here, and the box
                // reaches to it. it is a corner of the piece placed before
                // this one, already in the world, moved again by this piece's
                // matrix. for the first piece placed it is unset
                point_set(&corners[0], 0.0F, 0.0F, 0.0F);
                point_set(&corners[1], 0.0F, 0.0F, 0.0F);
                point_set(&corners[2], 0.0F, 0.0F, 0.0F);
                point_set(&corners[3], 0.0F, 0.0F, 0.0F);
                point_set(&corners[4], 0.0F, 0.0F, 0.0F);
                point_set(&corners[5], 0.0F, 0.0F, 0.0F);
                point_set(&corners[6], 0.0F, 0.0F, 0.0F);
            }
            matrix_load_at(&piece->matrix, piece->point);
            for (int k = 0; k < 8; k++) {
                matrix_current_transform_point_in_place(&corners[k].x);
            }
            matrix_copy_inline(&collision->matrix, &matrix_current);
            matrix_invert_rigid();
            matrix_copy_inline(&collision->inverse, &matrix_current);
            // box.size holds the greatest coordinates until box.corner is
            // subtracted from it after the loop
            collision->box.corner.x = corners[0].x;
            collision->box.corner.y = corners[0].y;
            collision->box.corner.z = corners[0].z;
            collision->box.size.x = corners[0].x;
            collision->box.size.y = corners[0].y;
            collision->box.size.z = corners[0].z;
            for (int k = 1; k < 8; k++) {
                if (collision->box.corner.x > corners[k].x) {
                    collision->box.corner.x = corners[k].x;
                }
                if (collision->box.corner.y > corners[k].y) {
                    collision->box.corner.y = corners[k].y;
                }
                if (collision->box.corner.z > corners[k].z) {
                    collision->box.corner.z = corners[k].z;
                }
                if (corners[k].x > collision->box.size.x) {
                    collision->box.size.x = corners[k].x;
                }
                if (corners[k].y > collision->box.size.y) {
                    collision->box.size.y = corners[k].y;
                }
                if (corners[k].z > collision->box.size.z) {
                    collision->box.size.z = corners[k].z;
                }
            }
            collision->box.size.x -= collision->box.corner.x;
            collision->box.size.y -= collision->box.corner.y;
            collision->box.size.z -= collision->box.corner.z;
        }
        bool built = stage_collision->pieces[i].edge_first != EDGE_NONE;
        // @hack spelling: !built can replace the built ^ used test
        if ((built ^ piece->used) && piece->used) {
            unsigned short first;
            unsigned short end;
            mesh_edges_build(stages[index].model, piece->mesh,
                             stage_collision->edges, &first, &end);
            stage_collision->pieces[i].edge_first = first;
            stage_collision->pieces[i].edge_end = end;
        }
    }
}

void stage_collision_rebuild(unsigned short id)
{
    unsigned char index = stage_find_inline(id);
    if (index < STAGES) {
        stage_collision_reset(index);
        stage_collision_place(index);
    }
}
