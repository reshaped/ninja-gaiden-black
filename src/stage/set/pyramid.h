// the handlers of STG_PYRMD_01, whose SOBJ_PY_MIROR reflects the scene
#ifndef STAGE_SET_PYRAMID_H
#define STAGE_SET_PYRAMID_H

struct Stage;

// set receiver rules, mirror plane, SHADOW_MODE_IDLE and both pyramid
// visibility flags. reserve nodes for four glints. pyramid_draw dereferences
// null on allocation failure. church_nodes_rules_end handles teardown
int pyramid_start(Stage *stage);
// update shadows and sparks. the first SOBJ_PY_PYRMD controls the visibility
// and scroll flags. certain moves or motions of CHAR_S_ARU trigger sparks
// from CHAR_S_A_F. a missing CHAR_S_A_F then causes a read past units
int pyramid_step(void);
// draw the glints while pyramid_in_move_b returns 1. draw the mirror's
// reflection while the first SOBJ_PY_PYRMD is in move 6 and the player is near
// the mirror
int pyramid_draw(Stage *stage);

// return 1 while the first SOBJ_PY_PYRMD in play is in move 0xb and
// pyramid_move_not_6_8 (stage/piece/scroll.h) is 1, and 0 otherwise
unsigned char pyramid_in_move_b(void);

#endif
