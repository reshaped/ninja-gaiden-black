// the particle lists: taking one, and stepping and queueing every one taken

#include "particle/draw.h"
#include "particle/list.h"
#include "particle/particle.h"

ParticleList particle_lists[PARTICLE_LISTS];

void particle_lists_step(void)
{
    ParticleList *list = particle_lists;
    for (int i = 0; i < PARTICLE_LISTS; i++, list++) {
        if (list->used) {
            particle_list_step(list);
        }
    }
}

void particle_lists_queue(void)
{
    ParticleList *list = particle_lists;
    for (int i = 0; i < PARTICLE_LISTS; i++, list++) {
        if (!list->used) {
            continue;
        }
        // @hack type: cast draw from short to unsigned short instead of
        // switching on it directly
        switch ((unsigned short)list->draw) {
        case PARTICLE_DRAW_ANIMATED:
        case PARTICLE_DRAW_MESHES:
            particle_list_queue_meshes(list);
            break;
        case PARTICLE_DRAW_TRAILS:
            particle_list_queue_trails(list);
            break;
        case PARTICLE_DRAW_STRIPS:
            particle_list_queue_strips(list);
            break;
        // @hack spelling: place this case here instead of following the
        // declaration order in ParticleDraw
        case PARTICLE_DRAW_DISTORTION:
            particle_list_queue_distortion(list);
            break;
        case PARTICLE_DRAW_PLACED:
            particle_list_place(list);
            break;
        case PARTICLE_DRAW_QUEUED:
            particle_list_queue_item(list);
            break;
        }
    }
}

ParticleList *particle_list_take(Model *model, short draw, ParticleStep *step,
                                 EffectMeshes *meshes)
{
    int i;
    ParticleList *list;
    for (i = 0, list = particle_lists; i < PARTICLE_LISTS; i++, list++) {
        if (list->used != 1) {
            particle_list_release(list);
            list->used = 1;
            list->draw = draw;
            list->step = step;
            list->model = model;
            list->meshes = meshes;
            return list;
        }
    }
    return 0;
}
