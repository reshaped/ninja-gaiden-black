#include "character/info.h"
#include "character/player.h"
#include "contact/strike.h"
#include "game/mode.h"
#include "game/play.h"
#include "game/requests.h"
#include "game/world.h"
#include "item/inventory.h"
#include "item/table.h"
#include "map/map.h"
#include "map/memory.h"
#include "map/music.h"
#include "map/play.h"
#include "map/suspend.h"
#include "menu/front_end.h"
#include "menu/request.h"
#include "menu/saves_screen.h"
#include "save/player_state.h"
#include "save/saved_game.h"
#include "save/system_save.h"
#include "save/watched_totals.h"
#include "screen/spin.h"
#include "sound/channel.h"
#include "sound/play.h"
#include "system/task.h"
#include "unit/kinds.h"
#include "unit/unit.h"

void character_revive(CharacterInfo *info);

char screen_spin_ticks_released;

char screen_spin_time_released;

void player_items_pending_give(void)
{
    if (player_items_pending_state == PENDING_ITEMS_WAITING) {
        for (int i = 0; i < CHARACTER_SLOTS; i++) {
            if (player_items_pending[i] != ITEM_NONE) {
                player_slot_set(i, player_items_pending[i]);
                player_items_pending[i] = ITEM_NONE;
            }
        }
        player_items_pending_state = PENDING_ITEMS_LOADING;
    } else if (player_items_pending_state == PENDING_ITEMS_LOADING) {
        if (!player_slots_check()) {
            player_items_pending_state = PENDING_ITEMS_DONE;
        }
    }
}

void load_cover_step(void)
{
    if (load_cover_request == LOAD_COVER_REQUEST_COVER) {
        if (load_cover_state != LOAD_COVER_NONE) {
            load_cover_state = LOAD_COVER_STOPPING;
            // @hack spelling: jump over cover startup instead of using an else
            goto step;
        }
        load_cover_state = LOAD_COVER_STARTING;
        load_cover_request = LOAD_COVER_REQUEST_NONE;
    } else if (load_cover_request == LOAD_COVER_REQUEST_STOP) {
        if (load_cover_state == LOAD_COVER_COVERING) {
            load_cover_state = LOAD_COVER_STOPPING;
        }
        load_cover_request = LOAD_COVER_REQUEST_NONE;
    }
step:
    switch (load_cover_state) {
    case LOAD_COVER_STARTING:
        menus_out++;
        load_cover_start();
        load_cover_state = LOAD_COVER_COVERING;
        break;
    case LOAD_COVER_COVERING:
        load_cover_queue();
        break;
    case LOAD_COVER_STOPPING:
        load_cover_end();
        if (menus_out > 0) {
            menus_out--;
        }
        load_cover_state = LOAD_COVER_NONE;
        break;
    }
}

void screen_spin_step(void)
{
    if (screen_spin_request == SCREEN_SPIN_REQUEST_END) {
        screen_spin_state = SCREEN_SPIN_ENDING;
        screen_spin_request = SCREEN_SPIN_REQUEST_NONE;
    } else if (screen_spin_request == SCREEN_SPIN_REQUEST_RESTART) {
        if (screen_spin_state != SCREEN_SPIN_NONE) {
            screen_spin_state = SCREEN_SPIN_ENDING_BEGUN;
        } else {
            screen_spin_state = SCREEN_SPIN_STARTING;
            screen_spin_request = SCREEN_SPIN_REQUEST_NONE;
        }
    } else if (screen_spin_request == SCREEN_SPIN_REQUEST_END_RUNNING) {
        if (screen_spin_state == SCREEN_SPIN_RUNNING) {
            screen_spin_state = SCREEN_SPIN_ENDING_BEGUN;
            screen_spin_request = SCREEN_SPIN_REQUEST_NONE;
        } else if (screen_spin_state != SCREEN_SPIN_NONE) {
            screen_spin_request = SCREEN_SPIN_REQUEST_NONE;
        }
    }
    switch (screen_spin_state) {
    case SCREEN_SPIN_ENDING:
        screen_spin_time_released = 1;
        screen_spin_ticks_released = 1;
        screen_spin_state = SCREEN_SPIN_NONE;
        break;
    case SCREEN_SPIN_STARTING:
        screen_spin_start();
        screen_spin_state = SCREEN_SPIN_RUNNING;
        break;
    // @hack spelling: duplicate the body shared with SCREEN_SPIN_ENDING
    case SCREEN_SPIN_ENDING_BEGUN:
        screen_spin_time_released = 1;
        screen_spin_ticks_released = 1;
        screen_spin_state = SCREEN_SPIN_NONE;
        break;
    }
}

void music_override_start(int music)
{
    if (music_overriding && music == music_override) {
        return;
    }
    music_overriding = 1;
    music_override = music;
    if (music != MUSIC_NONE) {
        music_play_fading_in(music, 100, EVENT_MUSIC_FADE_FRAMES);
    } else {
        music_fade(100, FADE_FROM_CURRENT, EVENT_MUSIC_FADE_FRAMES);
    }
}

void music_override_end(void)
{
    if (!music_overriding) {
        return;
    }
    music_overriding = 0;
    music_override = MUSIC_NONE;
    if (event_music_held) {
        if (event_music != MUSIC_NONE) {
            music_play_fading_in(event_music, 100, EVENT_MUSIC_FADE_FRAMES);
        } else {
            music_fade(100, FADE_FROM_CURRENT, EVENT_MUSIC_FADE_FRAMES);
        }
    } else if (!music_up) {
        music_fade(0, FADE_FROM_CURRENT, EVENT_MUSIC_FADE_FRAMES);
    }
}

bool unit_down_unless_revived(Unit *unit)
{
    bool down = true;
    int index = unit - units;
    if (index < 0 || index >= UNITS) {
        return true;
    }
    CharacterInfo *info = &character_infos[unit->record];
    if (!info->in_use) {
        return true;
    }
    if (info->health_total > 0) {
        return false;
    }
    if (index != 0) {
        return true;
    }
    if (inventory_count(ITEM_RE_MAX)) {
        character_revive(info);
        inventory_add(ITEM_RE_MAX, -1);
        down = false;
    }
    return down;
}

// minimum invulnerability after revival, in steps
#define REVIVE_INVULNERABLE_STEPS 180
// delay before the revive screen, in steps
#define REVIVE_SCREEN_DELAY_STEPS 30

// info must belong to the player. restore one point per active health word and
// delay control until the revive screen finishes
void character_revive(CharacterInfo *info)
{
    info->health_total = 0;
    for (int i = 0; i < HEALTH_WORDS; i++) {
        if (info->health[i] != HEALTH_UNUSED) {
            info->health[i] = 1;
            info->health_total++;
        }
    }
    player_invulnerable_steps_raise(REVIVE_INVULNERABLE_STEPS);
    player_revive_steps = REVIVE_SCREEN_DELAY_STEPS;
    player_control_set(0);
    // @hack spelling: both flags could share one test for the player
    if (info - character_infos == 0) {
        watched_changed[WATCHED_PLAYER_HEALTH_TOTAL] = 1;
    }
    if (info - character_infos == 0) {
        watched_changed[WATCHED_PLAYER_HEALTH] = 1;
    }
}

unsigned int save_point_run(unsigned short install_list)
{
    player_state_save_with_map_in_frame(install_list, units[0].position,
                                        &units[0].matrices[0]);
    map_memory_save(map_current);
    map_memory_mark_events(map_current);
    // @hack redundant: all slot numbers already fit in a byte
    return (unsigned char)save_screen_run();
}

int save_screen_run(void)
{
    player_control_set(0);
    play_hold = PLAY_TASKS_HELD;
    map_suspend_for_save();
    save_entry = &saved_game;
    save_entry_size = sizeof(SavedGame);
    menu_task_start(MENU_TASK_SAVE_GAME, TASK_MENUS);
    pad_notice_allowed_in_play = 1;
    do {
        task_yield(1);
    } while (!menu_done);
    pad_notice_allowed_in_play = 0;
    map_resume(1);
    play_hold = PLAY_TASKS_RUNNING;
    player_control_set(1);
    // @hack redundant: narrow the slot to a byte before returning an int
    unsigned char slot = (unsigned char)last_saved_slot;
    if (last_saved_slot == SAVE_SLOT_NONE) {
        slot = SAVE_SLOTS;
    }
    return slot;
}
