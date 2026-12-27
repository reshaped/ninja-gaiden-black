// launch data exchanged with other titles
#ifndef MENU_LAUNCH_H
#define MENU_LAUNCH_H

// launch types accepted by launch_hand_over_apply (game/boot.h)
#define LAUNCH_GAME 2 // from the code menu
#define LAUNCH_SETTINGS 3 // from the title launch screen

// launch flags pack the save slot in the low byte, the language in the next
// byte and the pad port from bit 16 up. a slot at or above SAVE_SLOTS
// (save/system_save.h) means no saved game.
//
// the OR with last_saved_slot uses no mask, so SAVE_SLOT_NONE also sets
// language and port bits
#define LAUNCH_FLAGS_SLOT 0xff
#define LAUNCH_FLAGS_NO_SLOT 0xff
#define LAUNCH_FLAGS_LANGUAGE_SHIFT 8
#define LAUNCH_FLAGS_PORT_SHIFT 16

struct GameHandover {
    char path[256]; // back to this title
    int game; // these three are from code_menu_values (menu/code_menu.h)
    int code;
    int unk_108; // 2 at a launch. nothing in this title reads it
    int unk_10c; // always 0
    int port; // the player's pad
    unsigned char ramp[256]; // gamma_ramp.red (render/graphics.h)
    int effects_attenuation; // channel_attenuation(effects_level)
    unsigned int flags; // LAUNCH_FLAGS_
};

struct SettingsHandover {
    char path[256]; // back to this title
    int unk_100; // always 0
    int port; // the player's pad
    unsigned char ramp[256]; // gamma_ramp.red (render/graphics.h)
    int effects_attenuation; // channel_attenuation(effects_level * 2)
    unsigned int flags; // LAUNCH_FLAGS_
    int settings[2]; // the launch panel's rows, the top one first
};

union LaunchPayload {
    GameHandover game; // for LAUNCH_GAME
    SettingsHandover settings; // for LAUNCH_SETTINGS
};

// the MAX_LAUNCH_DATA_SIZE bytes (xbox.h) that a launch carries
struct LaunchData {
    char unk_0[0x220]; // no code uses it by name
    int kind; // a LAUNCH_ kind
    LaunchPayload payload;
    char unk_440[0x7c0]; // no code uses it by name
};

// launch data for the code menu. storage_notice overwrites it with
// LD_LAUNCH_DASHBOARD to open the dashboard
extern LaunchData launch_data_sent;
// data received from the launching title. launch_data_kept (system/main.h)
// points here or stays null if no data arrived
extern LaunchData launch_data;

#endif
