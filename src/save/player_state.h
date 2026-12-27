// the player and the map, as the saved game keeps them for play to resume
// from. the three player_state_save functions do nothing while the player's
// CharacterInfo is not in use
#ifndef SAVE_PLAYER_STATE_H
#define SAVE_PLAYER_STATE_H

#include "math/matrix.h"
#include "math/vector.h"

#define PLAYER_START_SLOT_NONE 0xffff // no start move
#define INSTALL_LIST_NONE 0xffff // no extra archive list

// save health, points, slot items, color set, position and matrix. also keep
// reverb, lighting, fog and the map fade preset from screen_shade. set
// player_kept to 1. PLAYER_START_SLOT_NONE saves MOVE_NONE. otherwise the low
// byte of start_slot selects the move via unit_move_for_slot
void player_state_save(unsigned short start_slot, const Vector *position,
                       const Matrix *matrix);
// player_state_save, with the map kept too: the chapter, the map, its area
// stages, the player's stage and the file blocks. install_list is the extra
// list of archives that install_extra_step installs as play resumes
void player_state_save_with_map(unsigned short install_list,
                                unsigned short start_slot,
                                const Vector *position, const Matrix *matrix);
// save the same state as player_state_save_with_map without a start move.
// convert the world position and rotation to the current map frame
void player_state_save_with_map_in_frame(unsigned short install_list,
                                         const float *point,
                                         const Matrix *turn);
// make the kept chapter current, and make the kept map and stage the next
// ones. it clears no_revive and the saved game's level in progress
void play_state_restore(void);
// restore the player if player_kept is set. a false place leaves position,
// matrix and start move unchanged. preserve the color set while the first fade
// on the player's model still has frames left
void player_state_restore(bool place);

#endif
