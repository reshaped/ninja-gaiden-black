#include "model/node.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/pass_states.h"
#include "system/task.h"
#ifdef NGB_ARM64
#include "flash_step_hooks.h"
#endif

void draw_task(void)
{
    draw_queue_reset();
    nodes_clear();
    pass_states_count = 0;
    state_command_count = 0;
    for (;;) {
        task_leave(1);
#ifdef NGB_ARM64
        // the port's flash step is last, so a full pool drops its items alone
        if (ngb::flash_step) {
            ngb::flash_step->draw();
        }
#endif
        draw_queue_run(DRAW_GROUP_FRAME);
        draw_queue_reset();
        // @bug logic: at 30 fps a frame takes two steps. only the second queues
        // draws, so the first saves zero counts here. effects on the second
        // step always see empty pools
        mesh_draw_count_before = mesh_draw_count;
        part_draw_count_before = part_draw_count;
        mesh_draw_count = 0;
        part_draw_count = 0;
        pass_states_count = 0;
        state_command_count = 0;
        // each node's state list points into the pools just reset
        ModelNode *node = &nodes[NODES];
        while (node > nodes) {
            node--;
            node->states = 0;
        }
    }
}
