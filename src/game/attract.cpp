#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include "camera/rig.h"
#include "camera/script.h"
#include "file/block.h"
#include "file/load.h"
#include "file/loaded.h"
#include "game/data_file.h"
#include "game/frame.h"
#include "game/mode.h"
#include "game/mode_files.h"
#include "game/play.h"
#include "game/screens.h"
#include "game/world.h"
#include "input/gamepad.h"
#include "input/pad.h"
#include "map/ids.h"
#include "map/load.h"
#include "map/map.h"
#include "menu/banner.h"
#include "menu/choice.h"
#include "movie/movie.h"
#include "save/saved_game.h"
#include "save/system_save.h"
#include "scene/loads.h"
#include "scene/scene.h"
#include "screen/dissolve.h"
#include "screen/screen.h"
#include "sound/channel.h"
#include "sound/play.h"
#include "sound/stream.h"
#include "system/task.h"
#include "ui/sprite_script.h"
#include "unit/unit.h"
#include "game/attract/values.inc"

// indices into attract_turn_kinds
enum {
    ATTRACT_PAUSE,
    ATTRACT_MOVIE,
    ATTRACT_TITLE, // load the scene's map behind the title
    ATTRACT_TITLE_WAIT,
    ATTRACT_DEMO,
    ATTRACT_JUMP
};

struct AttractTurn {
    unsigned char kind; // ATTRACT_ code
    unsigned char pad_1;
    // movie ID, scene ID for a title or demo, or destination index for a jump
    unsigned short value;
};

#define ATTRACT_BANNER_TITLE 5

// banner to display when the demo ends
struct AttractDemoBanner {
    int scene;
    // sprite script kind or ATTRACT_BANNER_TITLE
    int kind;
};

struct AttractState {
    int steps; // steps since the turn began
    unsigned char done; // end this turn
    unsigned char next_asked; // request preparation of the next turn
    unsigned char kind; // ATTRACT_ code
    unsigned char index; // index in attract_turns
};

typedef void (*AttractTurnHandler)(AttractState *state);

struct AttractTurnKind {
    AttractTurnHandler prepare; // during the preceding turn
    AttractTurnHandler start;
    AttractTurnHandler run; // once per step
    AttractTurnHandler finish; // on normal completion
    AttractTurnHandler skip; // on early exit via input
    // opening the menu from ATTRACT_TITLE_WAIT calls the next turn's leave,
    // even if its prepare never ran
    AttractTurnHandler leave;
};

void attract_restart(void);
void attract_run(void);
void attract_skip_on_input(AttractState *state);
unsigned char attract_next_kind(unsigned char index);
void attract_advance_to(AttractState *state, unsigned char kind);
void attract_pause_run(AttractState *state);
void attract_movie_start(AttractState *state);
void attract_movie_run(AttractState *state);
void attract_movie_finish(AttractState *state);
void attract_title_start(AttractState *state);
void attract_title_run(AttractState *state);
void attract_title_wait_run(AttractState *state);
void attract_demo_prepare(AttractState *state);
void attract_demo_start(AttractState *state);
void attract_demo_run(AttractState *state);
void attract_demo_finish(AttractState *state);
void attract_demo_skip(AttractState *state);
void attract_demo_leave(AttractState *state);

// @hack spelling: repeat the lookup instead of calling scene_map
static __forceinline unsigned short attract_turn_map(const AttractTurn *turn)
{
    unsigned short scene = turn->value;
    for (int i = 0; scene_maps[i].key != SCENE_NONE; i++) {
        if (scene == scene_maps[i].key) {
            return scene_maps[i].value;
        }
    }
    return MAP_YASIKI_00;
}

#define ATTRACT_DEMO_BANNERS 5

AttractDemoBanner attract_demo_banners[ATTRACT_DEMO_BANNERS] = {
#include "game/attract/attract_demo_banners.inc"
};

AttractTurn attract_turns[18] = {
#include "game/attract/attract_turns.inc"
};

// follow at most one jump
static inline unsigned char attract_index_after(unsigned char index)
{
    unsigned char next = index + 1;
    if (attract_turns[next].kind == ATTRACT_JUMP) {
        next = (unsigned char)attract_turns[next].value;
    }
    return next;
}

static void attract_turn_nothing(AttractState *state)
{
}

// jumps have no handlers
AttractTurnKind attract_turn_kinds[5] = {
    {attract_turn_nothing, attract_turn_nothing, attract_pause_run,
     attract_turn_nothing, attract_turn_nothing, attract_turn_nothing},
    {attract_turn_nothing, attract_movie_start, attract_movie_run,
     attract_movie_finish, attract_movie_finish, attract_turn_nothing},
    {attract_turn_nothing, attract_title_start, attract_title_run,
     attract_turn_nothing, attract_turn_nothing, attract_turn_nothing},
    {attract_turn_nothing, attract_turn_nothing, attract_title_wait_run,
     attract_turn_nothing, attract_turn_nothing, attract_turn_nothing},
    {attract_demo_prepare, attract_demo_start, attract_demo_run,
     attract_demo_finish, attract_demo_skip, attract_demo_leave},
};

int unread_4283b0[5] = {
#include "game/attract/unread_4283b0.inc"
};

int attract_title_steps = ATTRACT_TITLE_STEPS_INITIAL;

int attract_title_steps_voiced = ATTRACT_TITLE_STEPS_VOICED_INITIAL;

unsigned char attract_title_voice;

// set permanently on the first full restart of the attract sequence
unsigned char attract_restarted = 0;

// cleared as a demo starts, and still 0 while the script after it replaces the
// title. the first press then brings back the title and the second opens the
// menu
int attract_title_plain;

AttractState attract_state;

float player_alpha_kept;

static inline void play_files_release(void)
{
    FileAddress first = (FileAddress)loaded_files[LOADED_PLAY_FILES].data;
    FileAddress last = file_heap_high();
    file_blocks_set_kept_in_range(first, last, 0);
    load_queue_unload_range(first, last);
}

void mode_attract_step(void)
{
    if (game_mode_before != game_mode) {
        if (game_mode_before == MODE_MENU_FADE) {
            if (!attract_restarted) {
                attract_state.steps = 0;
                attract_state.index = 0;
                attract_state.done = 0;
                attract_state.next_asked = 0;
                attract_state.kind = attract_turns[0].kind;
                // @hack redundant: attract_advance_to finds the first title
                while (attract_state.kind != ATTRACT_TITLE) {
                    unsigned char index =
                        attract_index_after(attract_state.index);
                    attract_state.index = index;
                    attract_state.kind = attract_turns[index].kind;
                }
            }
            attract_advance_to(&attract_state, ATTRACT_TITLE);
            // MODE_MENU_FADE already opened the title screen. skip its first
            // step
            attract_state.steps = 1;
        } else if (game_mode_before == MODE_PLAY_END) {
            attract_advance_to(&attract_state, ATTRACT_TITLE);
            attract_state.steps = 0;
        } else {
            attract_restart();
            attract_title_voice = TITLE_VOICE_FROM_ATTRACT;
        }
        attract_title_plain = 1;
    }
    attract_skip_on_input(&attract_state);
    if (game_mode == MODE_ATTRACT) {
        attract_run();
    }
}

void attract_restart(void)
{
    attract_state.steps = 0;
    attract_state.index = 0;
    attract_state.done = 0;
    attract_state.next_asked = 0;
    attract_state.kind = attract_turns[0].kind;
    screen_effects_clear();
    screens_reset();
    attract_restarted = 1;
}

void attract_run(void)
{
    if (attract_state.steps == 0) {
        if (load_queue_busy_inline()) {
            return;
        }
        attract_turn_kinds[attract_state.kind].start(&attract_state);
    }
    attract_turn_kinds[attract_state.kind].run(&attract_state);
    if (attract_state.steps < INT_MAX) {
        attract_state.steps++;
    }
    if (attract_state.done) {
        attract_turn_kinds[attract_state.kind].finish(&attract_state);
        unsigned char index = attract_index_after(attract_state.index);
        attract_state.index = index;
        attract_state.done = 0;
        attract_state.steps = 0;
        attract_state.next_asked = 0;
        attract_state.kind = attract_turns[index].kind;
    } else if (attract_state.next_asked) {
        attract_turn_kinds[attract_next_kind(attract_state.index)].prepare(
            &attract_state);
        attract_state.next_asked = 0;
    }
}

// return 1 and set *port to the first pad with Start or A pressed. otherwise
// return 0 and leave *port unchanged
int pads_find_start(unsigned char *port)
{
    for (int i = 0; i < PAD_PORTS; i++) {
        // @hack spelling: separate tests for Start and A, one mask suffices
        if (pads[i].pressed & PAD_START || pads[i].pressed & PAD_A) {
            *port = i;
            return 1;
        }
    }
    return 0;
}

// a newly connected pad counts as input. thumb buttons count while held.
// the D-pad and stick directions do not count
// @hack spelling: test buttons individually instead of using one mask for
// pressed and one for held
int pads_any_input(void)
{
    for (int i = 0; i < PAD_PORTS; i++) {
        if (pads[i].pressed & PAD_START) {
            return 1;
        }
        if (pads[i].pressed & PAD_BACK) {
            return 1;
        }
        if (pads[i].pressed & PAD_A) {
            return 1;
        }
        if (pads[i].pressed & PAD_B) {
            return 1;
        }
        if (pads[i].pressed & PAD_X) {
            return 1;
        }
        if (pads[i].pressed & PAD_Y) {
            return 1;
        }
        if (pads[i].pressed & PAD_BLACK) {
            return 1;
        }
        if (pads[i].pressed & PAD_WHITE) {
            return 1;
        }
        if (pads[i].held & PAD_LEFT_THUMB) {
            return 1;
        }
        if (pads[i].held & PAD_RIGHT_THUMB) {
            return 1;
        }
        if (pads[i].pressed & PAD_LEFT_TRIGGER) {
            return 1;
        }
        if (pads[i].pressed & PAD_RIGHT_TRIGGER) {
            return 1;
        }
        if (gamepads_inserted & (1 << i)) {
            return 1;
        }
    }
    return 0;
}

#define TITLE_RESTART_DISSOLVE_STEPS 30
#define SKIP_DISSOLVE_STEPS 20
#define SKIP_FADE_FRAMES 10 // audio fade

// wait for the title entrance and dissolve to finish before accepting Start or
// A. other turns accept any input recognized by pads_any_input
void attract_skip_on_input(AttractState *state)
{
    unsigned char kind = state->kind;
    if (kind == ATTRACT_TITLE_WAIT || kind == ATTRACT_TITLE) {
        // @hack spelling: passed and wait default to zero. the timer comparison
        // is only needed in TITLE_ENTERING
        unsigned int passed = 0;
        unsigned int wait = 0;
        if (menu_banner.title.mode == TITLE_ENTERING) {
            passed = menu_banner.title.steps;
            wait = title_screen_rise_steps + title_screen_enter_steps;
        }
        if (passed < wait) {
            return;
        }
        unsigned char port;
        if (!pads_find_start(&port)) {
            return;
        }
        if (screen_flags & SCREEN_DISSOLVING) {
            return;
        }
        if (attract_title_plain) {
            if (kind == ATTRACT_TITLE_WAIT) {
                attract_turn_kinds[attract_next_kind(state->index)].leave(
                    state);
            }
            menu_banner.title.steps = 0;
            menu_banner.title.mode = TITLE_LEAVING;
            player_pads[0] = port;
            game_mode = MODE_MENU_FADE;
        } else {
            state->steps = 0;
            attract_title_plain = 1;
            menu_banner.title.steps = 0;
            menu_banner.title.mode = TITLE_SHOWN;
            menu_banner.title.demo_started = 0;
            screen_dissolve_start(TITLE_RESTART_DISSOLVE_STEPS, 0.0F);
        }
        return;
    }
    if (!pads_any_input()) {
        return;
    }
    attract_turn_kinds[kind].skip(state);
    state->done = 0;
    state->next_asked = 0;
    state->steps = 0;
    attract_title_plain = 1;
    if (state->kind != ATTRACT_MOVIE) {
        menu_banner.title.steps = 0;
        menu_banner.title.mode = TITLE_SHOWN;
        menu_banner.title.demo_started = 0;
    }
    attract_advance_to(state, ATTRACT_TITLE);
    // @bug logic: attract_advance_to already changed the kind to ATTRACT_TITLE,
    // so even skipping a demo dissolves the screen and fades the sound
    if (state->kind == ATTRACT_DEMO) {
        return;
    }
    screen_dissolve_start(SKIP_DISSOLVE_STEPS, 0.0F);
    for (int i = 0; i < SOUND_CHANNELS; i++) {
        channel_fade(i, FADE_FROM_CURRENT, 0, SKIP_FADE_FRAMES);
    }
}

unsigned char attract_next_kind(unsigned char index)
{
    return attract_turns[attract_index_after(index)].kind;
}

// stay on this turn if it already has the requested kind
void attract_advance_to(AttractState *state, unsigned char kind)
{
    while (state->kind != kind) {
        unsigned char index = attract_index_after(state->index);
        state->index = index;
        state->kind = attract_turns[index].kind;
    }
}

#define ATTRACT_PAUSE_SECONDS 3

void attract_pause_run(AttractState *state)
{
    if (steps_per_second * ATTRACT_PAUSE_SECONDS <= state->steps) {
        state->done = 1;
    }
}

void attract_movie_start(AttractState *state)
{
    FileAddress memory;
    FileAddress first_texture;
    FileAddress second_texture;
    movie_play_prepare(&memory, &first_texture, &second_texture,
                       attract_turns[state->index].value);
    movie_play(attract_turns[state->index].value, memory, first_texture,
               second_texture);
}

void attract_movie_run(AttractState *state)
{
    if (movie_step()) {
        state->done = 1;
    }
}

void attract_movie_finish(AttractState *state)
{
    movie_play_finish();
}

void attract_title_start(AttractState *state)
{
    if (menu_banner.title.mode == TITLE_OFF) {
        menu_banner.title.steps = 0;
        menu_banner.title.mode = TITLE_ENTERING;
        menu_banner.title.demo_started = 0;
    }
    choice_screen_enter();
    system_save_write();
}

// the title load ends when this file reaches LOADED_PLAYER_FILES
#define TITLE_LOADED_FILE 0x5f

// this title scene uses set 1 for the second unlock. all others use set 5
#define SET_1_TITLE_SCENE 0x79

void attract_title_run(AttractState *state)
{
    if (state->steps == 1) {
        saved_game_reset(&saved_game);
        // @hack redundant: the random selection only reads initialized entries
        int sets[4];
        memset(sets, 0, sizeof(sets));
        int count = 0;
        // the title uses player sets 4 through 7 for unlocks 1 through 4.
        // SET_1_TITLE_SCENE substitutes set 1 for set 5
        if (system_save.player_sets_unlocked[0]) {
            sets[count++] = 4;
        }
        if (system_save.player_sets_unlocked[1]) {
            sets[count++] =
                attract_turns[state->index].value != SET_1_TITLE_SCENE ? 5 : 1;
        }
        if (system_save.player_sets_unlocked[2]) {
            sets[count++] = 6;
        }
        if (system_save.player_sets_unlocked[3]) {
            sets[count++] = 7;
        }
        saved_game.player_set = 0;
        if (count && rand() % 10 == 0) {
            saved_game.player_set = sets[rand() % count];
        }
        map_pending = attract_turn_map(&attract_turns[state->index]);
    } else if (state->steps > 1) {
        if (loading_busy()) {
            return;
        }
        if (file_address(
                TITLE_LOADED_FILE,
                (FileAddress)loaded_files[LOADED_PLAYER_FILES].data,
                (FileAddress)loaded_files[LOADED_PLAYER_FILES + 1].data)) {
            state->done = 1;
            return;
        }
        unsigned short map_pending_task_state = task_state(MAP_TASK);
        if (map_pending_task_state == TASK_ALIVE) {
            saved_game_reset(&saved_game);
            saved_game.player_set = 0;
            map_pending = scene_map(attract_turns[state->index].value);
        } else if (map_pending_task_state == 0) {
            map_pending_task_start();
        } else if (map_pending_task_state == TASK_STATE_HELD) {
            // @bug logic: task_state always pairs TASK_STATE_HELD with
            // TASK_ALIVE, so this branch never releases the map task
            tasks[MAP_TASK].flags &= ~TASK_HELD;
        }
    }
}

// after ten seconds, time the title by the voice track in 60ths of a second
#define TITLE_VOICE_STEPS_COUNTED 600

void attract_title_wait_run(AttractState *state)
{
    int waited = state->steps;
    int wait = attract_title_steps;
    if (attract_title_voice) {
        wait = attract_title_steps_voiced;
        if (waited > TITLE_VOICE_STEPS_COUNTED) {
            waited = track_time_played();
        }
    }
    if (state->steps == 1) {
        state->next_asked = 1;
        return;
    }
    if (wait <= waited) {
        state->done = 1;
        attract_title_voice = 0;
    }
}

void attract_demo_prepare(AttractState *state)
{
    scene_place_load(attract_turns[attract_index_after(state->index)].value);
}

// dissolve from the title or fade out the banner over the previous demo
#define DEMO_DISSOLVE_STEPS 30
#define DEMO_FADE_STEPS 60

// attract_demo_run skips the demo if its scene is not ready here
void attract_demo_start(AttractState *state)
{
    // @hack spelling: only the first lookup uses the local index. both could
    // read state->index directly
    int index = state->index;
    if (scene_ready(attract_turns[index].value)) {
        unsigned short scene = attract_turns[state->index].value;
        tasks_release(play_tasks);
        scene_pending = scene;
        camera_system_reset(&camera_system);
        camera_request_script.start = 0;
        camera_request_script.unit = 0;
        camera_request_script.label = REQUEST_SCRIPT_NO_LABEL;
        if (attract_title_plain) {
            scripted_sprites_reset();
            menu_banner.title.fade = 1;
            menu_banner.title.fade_steps = 1;
            screen_dissolve_start(DEMO_DISSOLVE_STEPS, 0.0F);
        } else {
            menu_banner.title.fade = 0;
            menu_banner.title.fade_steps = DEMO_FADE_STEPS;
        }
        attract_title_plain = 0;
        menu_banner.title.demo_started = 1;
    }
}

void attract_demo_run(AttractState *state)
{
    if (scene_pending == SCENE_NONE && scene_current == SCENE_NONE) {
        state->done = 1;
    }
    // @hack link: sharing this loop with mode_play_step through an inline
    // helper changes both functions
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        // @hack spelling: test units[i].family instead of unit->family
        if (units[i].family != UNIT_NO_FAMILY) {
            if (unit == &units[0] && !world_paused) {
                player_alpha_kept = unit->alpha;
            }
            unit->alpha = 1.0F;
        }
    }
}

void attract_demo_finish(AttractState *state)
{
    play_end_reset();
    play_files_release();
    for (unsigned int i = 0; i < ATTRACT_DEMO_BANNERS; i++) {
        if (attract_demo_banners[i].scene ==
            attract_turns[state->index].value) {
            int kind = attract_demo_banners[i].kind;
            if (kind == ATTRACT_BANNER_TITLE) {
                attract_title_plain = 1;
                menu_banner.title.steps = 0;
                menu_banner.title.mode = TITLE_SHOWN;
                menu_banner.title.demo_started = 0;
            } else {
                title_screen_script_start(kind);
            }
            return;
        }
    }
}

void attract_demo_skip(AttractState *state)
{
    scene_close();
    play_end_reset();
    play_files_release();
}

void attract_demo_leave(AttractState *state)
{
    scene_close();
    play_end_reset();
    if (load_queue_busy_inline()) {
        load_queue_abort();
    }
    play_files_release();
}
