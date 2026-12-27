#ifndef CHARACTER_ACTION_H
#define CHARACTER_ACTION_H

// call after current_step_begin. an explicit start_move skips the rest of the
// action step. otherwise restart or advance the move if needed, then run the
// decision program. a transition can trigger effects and rumble even if a
// pending hit replaces the move in the same step
void current_action_step(void);

#endif
