#include "math/matrix.h"
#include "model/file.h"
#include "model/model.h"
#include "model/node.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"

void mesh_queue_unculled(Model *model, PassStates *states, int index,
                         const Matrix *matrix, float alpha)
{
    // a scale of 0 makes the radii of the mesh's spheres negative
    model_file_mesh_sphere_scale(model->file, index, 0.0F);
    mesh_queue(model, states, index, matrix, alpha, DRAW_GROUP_FRAME);
}

void mesh_queue_unculled_ignoring_scale(Model *model, PassStates *states,
                                        int index, const Matrix *matrix,
                                        float alpha, float scale)
{
    mesh_queue_unculled(model, states, index, matrix, alpha);
}

void node_mesh_queue_sized(Model *model, ModelNode *node, const float *size)
{
    float scale = size[0];
    if (size[1] > scale) {
        scale = size[1];
    }
    if (size[2] > scale) {
        scale = size[2];
    }
    if (scale < NODE_SCALE_LEAST) {
        scale = NODE_SCALE_LEAST;
    }
    node_mesh_queue_scaled(model, node, scale);
}
