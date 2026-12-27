#ifndef GAME_WORLD_H
#define GAME_WORLD_H

struct CharacterInfo;
struct SavedGame;
struct Stage;
struct Unit;

#define EVENT_ENTRY_NONE 0xffff // no selected event entry

extern SavedGame saved_game;
// scratch space for the save list and saved_game_reset_for_play
extern SavedGame saved_game_copy;
extern unsigned char unread_db9320;
extern unsigned char unread_db9321;
// active entry in each ModelCameraSection.settings array
extern unsigned char model_camera_settings_index;
// 1 while characters may act in a scene (SCENE_COMMAND_AS_IN_PLAY)
extern unsigned short scene_as_in_play;
extern "C" {
extern unsigned short unread_db9328;
extern unsigned short unread_db9334;
extern unsigned short unread_db9ad8;
// staged programs and events select the target ID. with EVENT_ENTRY_NONE,
// unit_is_aim_target rejects every unit
extern unsigned short event_entry_selected;
// CameraMode of the last rig to supply the view
extern unsigned char camera_rig_mode;
}

// start a new game at difficulty 1. the data file must be loaded to stock the
// shop. preserve summary_title, game_counts.taken, unk_165fc,
// charge_first_steps and charge_second_steps
void saved_game_reset(SavedGame *saved);
// clear the saved unit lists and back up the result in saved_game_copy.
// reset saved_game but restore difficulty, player_set_chosen, story_chapter,
// play_time, whole_game_ranked, whole_game_score, unk_1744f and the first two
// entries of unk_16600
void saved_game_reset_for_play(void);

// both resets release models only for entries in units or stages. for other
// records they clear the pointers without releasing the models

void unit_reset(Unit *unit);
// retain the map and set the stage ID to STG_TEST (0)
void stage_clear(Stage *stage);

// resets the side to SIDE_PLAYER
void character_info_reset(CharacterInfo *info);
// call before updating units, character info and saved_game each step. keep two
// previous steps of history. paused steps leave history unchanged
void histories_shift(void);
// release both models of each active unit and stage
void world_models_release(void);
// first index matching family, kind and number, or UNITS if absent
unsigned char unit_find(unsigned char family, unsigned short kind,
                        unsigned char number);

#endif
