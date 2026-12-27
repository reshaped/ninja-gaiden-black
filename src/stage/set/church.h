// STG_CHRCH_01 to _06 and their key puzzles
#ifndef STAGE_SET_CHURCH_H
#define STAGE_SET_CHURCH_H

struct ModelNode;
struct Stage;
struct StageMessage;

// free every node slot (model/node_slot.h), but remove no node. several stages
// share it as their reset
int church_node_slots_reset(void);
// give stage's node slots back and clear its receiver rules (shadow/light.h).
// several stages share it as their end
int church_nodes_rules_end(Stage *stage);

// STG_CHRCH_01, _02 and _06 install shadow receiver rules. _01 also sets
// shadow_mode to SHADOW_MODE_IDLE.
//
// _01 and _02 update the wind. in _02 and _06, signal 0 turns mesh 0x14 by a
// third of a turn. signal 1 resets the piece and holds it there while raised.
// reset before triggering another turn
int church_01_start(Stage *stage);
int church_01_step(Stage *stage, StageMessage *message);
int church_02_start(Stage *stage);
int church_02_step(Stage *stage, StageMessage *message);
int church_06_step(Stage *stage);
// use stage id's signals to control the wind. signal 2 restarts it on each
// call while raised. signal 3 stops it
void church_wind_switch(short id);

// STG_CHRCH_03 starts in SHADOW_MODE_IDLE, takes the nodes and points the
// caster rules at this stage. select receiver rules according to whether
// CHAR_ARUMA is present.
//
// outside scenes with CHAR_ARUMA present, suppress focus receivers and clear
// the screen to the fog color
int church_03_start(Stage *stage);
int church_03_step(Stage *stage);
int church_03_draw(Stage *stage, StageMessage *message);
// draw church_03_node_with_aruma while a CHAR_ARUMA is in play, and
// church_03_node_without_aruma while none is
void church_03_nodes_draw(Stage *stage);
extern ModelNode *church_03_node_with_aruma;
extern ModelNode *church_03_node_without_aruma;
// STG_CHRCH_03's scene 0xe. the draw places lights about the CHAR_ARUMA by
// scene_clock. late in the scene, sparks also fall from above the world's
// origin and bounce. nothing is drawn while no CHAR_ARUMA is in play
void church_03_scene_e_start(Stage *stage);
void church_03_scene_e_draw(Stage *stage);

// STG_CHRCH_04 starts in SHADOW_MODE_IDLE with receiver rules, rings and
// proximity nodes. in scenes the shared shadow aims halfway between CHAR_REI
// and CHAR_DOKU. if only one casts, the aim calculation reads past units.
//
// draw selects the caster rules, draws the nodes and applies proximity fog. end
// releases the nodes, ends the shadow and clears the rules
int church_04_start(Stage *stage);
int church_04_draw(Stage *stage);
int church_04_end(Stage *stage);
// three rings of three nodes orbit the world origin with their own fog. hide
// them during scenes or while ORBITERS_HIDDEN_FLAG is set
void church_04_rings_start(Stage *stage);
void church_04_rings_draw(Stage *stage);
// draw the proximity nodes by saved_game.proximity_level, which runs from 0 to
// PROXIMITY_LEVEL_FULL
void church_04_proximity_nodes_draw(Stage *stage);
// always drawn. one of its textures fades out as the level rises
extern ModelNode *church_04_proximity_node;
// drawn below a third of the full level. it fades out as the level rises
extern ModelNode *church_04_proximity_low_node;
// drawn above two thirds of the full level. it fades in as the level rises
extern ModelNode *church_04_proximity_high_node;

// STG_CHRCH_05. the start gives the stage its receiver rules and takes its
// node, whose mesh changes at chapter 12
int church_05_start(Stage *stage);
int church_05_draw(Stage *stage);
void church_05_node_draw(Stage *stage);
extern ModelNode *church_05_node;

// puzzle_run checks a sequence of wheel turns. turning the wrong way or
// overshooting a stop makes the sequence impossible to finish. the player
// can still give up. the stage parameter is unused
void church_keys_0_start(Stage *stage);
void church_keys_1_start(Stage *stage);
void church_keys_2_start(Stage *stage);
// run the puzzle a step and draw it, on the SOBJ_CH_KINKO in play. it returns
// PUZZLE_RUNNING until the puzzle has ended and faded out, then PUZZLE_SOLVED
// or CHURCH_KEYS_GIVEN_UP
#define CHURCH_KEYS_GIVEN_UP 2
unsigned char church_keys_step(Stage *stage);

#endif
