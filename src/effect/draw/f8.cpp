// the draw of EFFECT_OVERHEAD_OVERLAY

#include "camera/view.h"
#include "effect/draw.h"
#include "effect/effect.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "render/mesh_queue.h"

// mesh 0x34, laid over the view just beyond the near plane
void effect_overhead_overlay_draw(Effect *effect)
{
    Vector ahead;
    vector_subtract(&ahead, &camera.target, &camera.position);
    vector_set_length(&ahead, &ahead, camera.view_near + 0.001F);
    matrix_load_base();
    matrix_move(&ahead.x);
    matrix_move(&camera.position.x);
    matrix_multiply(&camera_matrices.rotation);
    mesh_queue_unculled(effect->model, 0, 0x34, &matrix_current,
                        effect->overhead_overlay.overlay_alpha);
}
