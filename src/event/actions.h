#ifndef EVENT_ACTIONS_H
#define EVENT_ACTIONS_H
#include <d3d8types.h>
#include "math/matrix.h"
#include "math/vector.h"

struct Event;

// a timing command sets the mode for every action up to the next timing command
#define ACTION_WAIT 0 // before the deadline
#define ACTION_NOW 1 // due this step
#define ACTION_LATE 2 // overdue in a pending group
#define ACTION_DONE 3 // due in a completed group

#define SAVE_REQUEST_WITH_SCREEN 1

// save_request_run consumes this request once
struct SaveRequest {
    Matrix rotation; // player orientation
    Vector position; // player position in map coordinates
    // save_request_run passes install_list and start_slot to
    // player_state_save_with_map
    unsigned short install_list;
    unsigned short start_slot;
    unsigned short event; // index in events
    unsigned char used; // 0 for no save, or SAVE_REQUEST_WITH_SCREEN
    char pad_57[9];
};

struct KeptPlayerPose {
    Matrix matrix; // the player's matrices[0]
    Vector point; // the player's position
    unsigned char kept; // cleared on restore
};

extern SaveRequest save_request;
extern KeptPlayerPose kept_player_pose;
// event_actions_run selects the font by language
extern int event_text_font;
// action_direction_set stores the world-space direction, kind and value.
// stage_build also writes them. nothing reads them
extern D3DVECTOR unread_direction;
extern int unread_direction_kind;
extern int unread_direction_value;

// state points to the group header. store EVENT_GROUP_DONE or
// EVENT_GROUP_PENDING there and return true for a completed group. next
// points to the closing EVENT_ACTIONS or EVENT_END. unknown opcodes loop
// forever
//
// a hold action can select several units. run the group once per unit in
// reverse order, starting with an empty template and applying it to the
// held unit at the end. only the final run determines completion
bool event_actions_run(Event *event, int event_index, unsigned int *state,
                       unsigned int **next);

// most actions return false while waiting and true after they run. an
// unfinished group retries next step. ACTION_LATE repeats even actions
// that already succeeded. ACTION_DONE reports success without acting
//
// unless specified, positions and directions use map coordinates. rotations
// use Y, X, Z order. offsets start at the map file base. a missing unit
// normally counts as success

// move an object to a world point, immediately for zero steps. a rotated map
// frame also rotates the displacement, so the object misses its destination
bool action_object_move_to(unsigned char mode, unsigned char index, float x,
                           float y, float z, int steps);
// set item velocity to reach the destination in steps. steps must be nonzero
bool action_item_send_toward(unsigned char mode, unsigned char index, float x,
                             float y, float z, unsigned int steps);
// save the player's pose for one restore
bool action_player_pose_keep(unsigned char mode);
bool action_player_pose_restore(unsigned char mode);
// replace matching placement words after the first. replacing
// PLACEMENT_TEST_END overruns the list. writing that value truncates it
bool action_placement_words_replace(unsigned char mode, int from, int to);
// set kind and data on all matching meshes. retry until a piece matches
bool action_stage_pieces_kind_set(unsigned short stage, unsigned char mode,
                                  unsigned char mesh, char kind, int offset);
// retry until the stage loads. the piece index is unchecked
bool action_stage_piece_shown_set(unsigned char mode, unsigned short stage,
                                  unsigned char index, unsigned char shown);
// fade to preset over steps, with a minimum duration of one step
bool action_screen_shade_start(unsigned char mode, int preset,
                               unsigned int steps);
bool action_direction_set(unsigned char mode, float x, float y, float z,
                          unsigned char kind, int value);
// rotate the shadow light over steps. zero steps applies the map rotation twice
bool action_shadow_direction_aim(unsigned char mode, int angle_x, int angle_y,
                                 unsigned int steps);
// fade the focus buffer's shadow away and back (shadow_fade_start)
bool action_shadow_fade(unsigned char mode, int away, int gone, int back);
// draw a line for one frame. red, green, blue and alpha are each 0 to 255
bool action_line_draw(float from_x, float from_y, float from_z, float to_x,
                      float to_y, float to_z, int red, int green, int blue,
                      int alpha, unsigned char mode);
// ease in over frames. zoom about the screen centre or (x, y) in pixels.
// shift by distance pixels at an angle measured anticlockwise from +x
bool action_screen_overlay_centred(unsigned char mode, int frames, float zoom);
bool action_screen_overlay_at(unsigned char mode, int frames, float zoom, int x,
                              int y);
bool action_screen_overlay_shifted(unsigned char mode, int frames, int unused,
                                   float radians, float distance);

#define ROOM_LINK_REMOVE 0
#define ROOM_LINK_ADD 1
// add or remove a two-way link to reach_room. other must be below ROOMS.
// ignored if reach_room is ROOM_NONE
bool action_room_link(unsigned char mode, unsigned char add,
                      unsigned char other);

// load actions queue files in ACTION_NOW. ACTION_LATE waits for an idle queue

// retain the unit files and their dependencies under this stage. call from
// a task since this waits for map streaming
bool action_linked_files_load(unsigned short stage, unsigned char mode,
                              unsigned char family, unsigned short kind);
// release files retained by action_linked_files_load
bool action_linked_files_release(unsigned char mode, unsigned short stage,
                                 unsigned char family, unsigned short kind);
// replace the inactive map frame. its ID stays MAP_NONE until loading
// finishes, then restore the placement commands from map memory
bool action_other_map_load(unsigned char mode, unsigned short map);
// retain stage files unless the stage is already loaded on the first step
bool action_stage_files_load(unsigned char mode, unsigned short stage);
// map must be the one in the inactive frame
bool action_stage_files_load_other(unsigned short map, unsigned short stage,
                                   unsigned char mode);
bool action_scene_files_load(unsigned char mode, unsigned short scene);

// remove members and clear DECISION_VARIABLE_GROUP. GROUP_NO_ID clears
// the variable for every ungrouped character
bool action_group_release(unsigned char mode, unsigned short group);
// set the variable for all members and stop the group. ignore GROUP_NO_ID
bool action_group_variable_set(unsigned char mode, unsigned short group,
                               unsigned char value);

// fade to full volume or silence over 30 frames. skip if already set,
// event_music_held or music_overriding
bool action_music_fade_up(unsigned char mode);
bool action_music_fade_down(unsigned char mode);
// hold the track until event_music_release. the fading variant fades in
// the new track for 90 frames, then fades out the old one for 90 more.
// MUSIC_NONE restores the current track to full volume. ignored during
// an override or if the same track is already held
bool action_music_set_fading_in(unsigned char mode, int sound);
bool action_music_set(int sound, unsigned char mode);
// fade the music to percent, 0 to 100, even while it is held or overridden
bool action_music_fade_to(unsigned char mode, int percent, int frames);
// release held music and fade out over 30 frames unless music_up is set
void event_music_release(void);

bool action_sound_play(unsigned char mode, int sound);
// start a sound at a point of the world, which must outlast the sound
bool action_sound_play_at(int sound, unsigned char mode,
                          const Vector *position);
// retry if the unit is missing. otherwise this reads the sound position
// through a null unit pointer
bool action_sound_play_on_unit(int sound, unsigned char family,
                               unsigned short kind, unsigned char number,
                               unsigned char mode);
// start at full level. fade existing channels for this sound to 100 over frames
bool action_sound_play_fading_up(unsigned char mode, int sound, int frames);
// fade streams out over 60 frames. fade other sounds and CHANNELS_ALL for five
// frames, then stop them
bool action_sound_fade_out(unsigned char mode, int sound);

// let the player act again (player_control_set, map/play.h)
bool action_player_control_on(unsigned char mode);
// enable or disable a PAD_ACTION_ of the player's pad (game/pads.h)
bool action_player_pad_action_enable(unsigned char mode, int action);
bool action_player_pad_action_disable(unsigned char mode, int action);
// disable player control and finish nonpersistent items. the second variant
// spares items that originally belonged to the player. pad-control moves
// reset to move 0
bool action_player_control_off(unsigned char mode);
bool action_player_control_off_keeping_items(unsigned char mode);

// each action copies localized text into its own slot. open boxes, prompts
// and captions reference that copy, so repeating an action changes the
// visible text
#define TEXT_DRAW_SLOT 0
#define TEXT_DRAW_ANCHORED_SLOT 1
#define TEXT_BOX_SLOT 2
#define TEXT_BOX_NOT_HOLDING_SLOT 3
#define TEXT_BOX_FADED_SLOT 5
#define PROMPT_OPEN_SLOT 6
#define PROMPT_SHOW_SLOT 7
// draw a text for this frame alone, at (x, y) in pixels
bool action_text_draw(unsigned char mode, const char *text, int x, int y);
bool action_text_draw_anchored(unsigned char mode, const char *text, int x,
                               int y, unsigned char anchor);
// open MAIN_BOX and hold play. all three variants leave draw order unset
// and report success even if the box fails to open
bool action_text_box_open(unsigned char mode, const char *text);
// closing the window releases a hold even though opening it takes none
bool action_text_box_open_not_holding(unsigned char mode, const char *text);
// use TEXT_BOX_FADED without a window or a hold
bool action_text_box_open_faded(unsigned char mode, const char *text);
// reveal each character over duration ticks at 60 Hz. ignore input during the
// reveal
bool action_text_box_reveal(unsigned char mode, int duration);
// take = 1 assigns the character a free life bar. other values clear that
// character's existing bar. parts above UNIT_WHOLE select the whole character
bool action_unit_bar_set(unsigned short kind, unsigned char mode,
                         unsigned char take, unsigned char number,
                         unsigned char part);
// draw image 0x119 for this frame alone, its bottom left at (x, y)
bool action_sprite_119_draw(unsigned char mode, int x, int y);

// scatter drops worth money, health and points at a point of the world
bool action_drops_at(float x, float y, float z, unsigned short money,
                     unsigned char mode, unsigned short health,
                     unsigned short points);
// scale health and points by the player's maxima. either drop the pickups
// at a world point or grant them directly
bool action_player_drops_at(unsigned char mode, float x, float y, float z,
                            float health_scale, float points_scale);
bool action_player_pickups_add(unsigned char mode, float health_scale,
                               float points_scale);
// raise points_max once per complete LIMIT_POINTS_STEP in amount
bool action_player_points_max_raise(unsigned char mode, unsigned short amount);
// choose a file row for this group. pinned choices survive. row 0 clears
// the choice except for CHAR_E_RYU in player set 5, which adds 5 even to 0
bool action_kind_row_choice_set(unsigned char family, unsigned short kind,
                                unsigned char choice, unsigned char mode);
// clamp level to LEVEL_NONE and set level_start_data from offset. pairs
// holds count words of (difficulty, step limit). use the first pair matching
// saved_game.difficulty or DIFFICULTIES, otherwise the last limit or zero
bool action_level_start_request(unsigned char mode, unsigned short level,
                                int pairs, int count, int offset, int operand);

// announce the remapped item. searching by the original ID and recording
// the replacement can create duplicate entries. a full list blocks new items
bool action_item_announce(unsigned char mode, unsigned short item);
// queue a save with this player pose and event index, then show the save screen
bool action_save_request(unsigned char mode, unsigned short install_list,
                         unsigned short start_slot, float x, float y, float z,
                         int angle_x, int angle_y, int angle_z,
                         unsigned short event);
// show the chapter screen or results for chapter number shown. whole = 0
// only fades out, but still releases a hold on play at the end
bool action_chapter_screen_show(unsigned char mode, unsigned char whole,
                                unsigned char shown);
bool action_results_show(unsigned char mode, unsigned char whole,
                         unsigned char shown);
// show the prompt for one step if the player can act
bool action_prompt_show(unsigned char mode, const char *text);
// wait for a button, menu_done or the deadline in action_steps. an early
// exit advances the clock to steps and stops rumble and unkept sounds
bool action_pad_button_wait(unsigned char mode, unsigned char unused,
                            unsigned char button, unsigned int steps,
                            Event *event);
// advance unless already at the last chapter, then set MAP_STATE_CLEARED
bool action_chapter_advance(unsigned char mode);
// clamp chapter_current to 15 and clear level_counts
bool action_chapter_current_set(unsigned char mode, unsigned char current);
// open a text as a caption (ui/text_box.h) centred at (x, y)
bool action_caption_open(const char *text, unsigned short x, unsigned short y,
                         unsigned char mode);
// grant and announce the item only at difficulty 0. ignore ITEM_NONE
bool action_item_give(unsigned char mode, unsigned short item, char count);

#endif
