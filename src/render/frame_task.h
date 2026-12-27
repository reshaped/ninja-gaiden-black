// prepare stage and unit nodes for draw_task
#ifndef RENDER_FRAME_TASK_H
#define RENDER_FRAME_TASK_H

// place nodes every step, even while paused. only the final step queues draws
void frame_task(void);

#endif
