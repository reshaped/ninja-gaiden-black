// the vertices the drifts draw from

#include "camera/view.h"
#include "math/vector.h"
#include "object/drift.h"

// a drift farther than DRIFT_FADE_NEAR from the camera loses alpha with the
// distance, but keeps DRIFT_FADE_LEAST of it
#define DRIFT_FADE_NEAR 10.0F
#define DRIFT_FADE_PER_UNIT 0.05F
#define DRIFT_FADE_LEAST 0.2F

unsigned int drifts_fill_vertices(DriftVertex *vertex, Drift *drift)
{
    unsigned int count = 0;
    for (int i = 0; i < DRIFTS; i++, drift++) {
        if (drift->life >= 0 && drift->move_life >= drift->life) {
            floats3_copy(vertex->position, drift->position);
            float alpha = drift->alpha;
            Vector position;
            floats3_copy(&position.x, drift->position);
            float distance =
                vector_distance_inline(&camera.position, &position);
            float fade =
                1.0F - (distance - DRIFT_FADE_NEAR) * DRIFT_FADE_PER_UNIT;
            if (fade < DRIFT_FADE_LEAST) {
                fade = DRIFT_FADE_LEAST;
            } else if (fade > 1.0F) {
                fade = 1.0F;
            }
            vertex->color = (int)(fade * alpha * 255.0F) << 24 | drift->color;
            vertex++;
            count++;
        }
    }
    return count;
}
