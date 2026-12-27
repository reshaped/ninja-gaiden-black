#include <d3d8types.h>
#include "file/pack.h"
#include "model/file.h"
#include "shadow/buffer.h"
#include "shadow/light.h"
#include "shadow/projector.h"

void shadow_projector_end(ShadowProjector *projector, void *argument)
{
    if (shadow_mode == SHADOW_MODE_RUN || shadow_mode == SHADOW_MODE_LIST) {
        shadow_casters_on = 0;
        if (projector->end) {
            projector->end(argument);
        }
        shadow_mode = SHADOW_MODE_IDLE;
    }
}

void shadow_projector_step(ShadowProjector *projector, void *argument)
{
    if (projector->want(argument) == PROJECTOR_START) {
        if (shadow_mode == SHADOW_MODE_IDLE) {
            shadow_mode = SHADOW_MODE_START;
        }
    } else if (projector->want(argument) == PROJECTOR_RESTART) {
        if (shadow_mode == SHADOW_MODE_IDLE) {
            shadow_mode = SHADOW_MODE_START;
        } else if (shadow_mode == SHADOW_MODE_RUN) {
            shadow_mode = SHADOW_MODE_RELIST;
        }
    } else if (shadow_mode == SHADOW_MODE_RUN ||
               shadow_mode == SHADOW_MODE_LIST) {
        shadow_mode = SHADOW_MODE_END;
    }
    switch (shadow_mode) {
    case SHADOW_MODE_START: {
        shadow_mode = SHADOW_MODE_LIST;
        caster_shadow_texture_set(
            model_file_texture(projector->model, projector->texture));
        break;
    }
    case SHADOW_MODE_LIST:
        shadow_casters_enable(1);
        shadow_casters_clear();
        if (projector->list(argument)) {
            shadow_mode = SHADOW_MODE_RUN;
        }
        // fall through
    case SHADOW_MODE_RUN:
        if (projector->draw(argument)) {
            caster_view_set();
            caster_shadow_draw();
        }
        break;
    case SHADOW_MODE_END:
        shadow_casters_on = 0;
        if (projector->end) {
            projector->end(argument);
        }
        shadow_mode = SHADOW_MODE_IDLE;
        break;
    case SHADOW_MODE_RELIST:
        shadow_casters_clear();
        if (projector->list(argument)) {
            shadow_mode = SHADOW_MODE_RUN;
        }
        break;
    }
}
