#ifndef ITEM_SCRIPT_SHOW_H
#define ITEM_SCRIPT_SHOW_H

// ItemFadeCommand.mode
enum ItemFadeMode {
    ITEM_FADE_NOW, // multiply Unit.alpha by alpha, unless world_paused
    ITEM_FADE_OVER_STEPS // fade to alpha over steps, and then drop the fade
};

// ITEM_COMMAND_FADE
struct ItemFadeCommand {
    unsigned short code;
    unsigned short mode; // an ItemFadeMode
    unsigned short steps;
    char pad_6[2];
    float alpha;
};

// ItemSoundCommand.mode
enum ItemSoundMode {
    ITEM_SOUND_PLAY,
    ITEM_SOUND_BY_SURFACE, // use the corresponding sound for target_surface
    ITEM_SOUND_VARIANT, // one of its variants, at random
    ITEM_SOUND_VARIANT_BY_SURFACE,
    ITEM_SOUND_STOP, // stop the sound, whoever plays it
    ITEM_SOUND_STOP_UNIT // stop the unit's every sound
};

// ITEM_COMMAND_SOUND
struct ItemSoundCommand {
    unsigned short code;
    unsigned short mode; // an ItemSoundMode
    int sound;
};

// ItemEffectCommand.data_from: the data the effect is given
enum ItemEffectData {
    ITEM_EFFECT_NO_DATA,
    ITEM_EFFECT_WORDS, // the command's words, for the call alone
    ITEM_EFFECT_TARGET // the target, or null where that is no character
};

// ITEM_COMMAND_EFFECT: an effect_request
struct ItemEffectCommand {
    unsigned short code;
    short words[3];
    unsigned char data_from; // an ItemEffectData
    unsigned char request; // an EFFECT_ number
    unsigned char target; // an ItemEffectTarget. the unit must have it
    unsigned char on;
};

#define ITEM_PARTS_SET_USED 0 // an ItemPartsCommand.mode

// ITEM_COMMAND_PARTS uses ITEM_PARTS_SET_USED to change one part_used flag.
// other modes set the part count and enable the first count parts of the model
struct ItemPartsCommand {
    unsigned short code;
    unsigned short mode;
    union {
        unsigned short part; // for ITEM_PARTS_SET_USED
        unsigned short count; // for any other mode. UNIT_PARTS at most
    };
    unsigned short used; // for ITEM_PARTS_SET_USED
};

// ITEM_COMMAND_AFTERIMAGE: the arguments of afterimage_command. any command but
// AFTERIMAGE_POSED_START is taken for AFTERIMAGE_POSED_FADE
struct ItemAfterimageCommand {
    unsigned short code;
    unsigned short command;
    unsigned short value;
    unsigned short a;
    unsigned short b;
    char pad_a[2];
};

// every other value plays from the item's position
#define ITEM_RUMBLE_UNPOSITIONED 0
#define ITEM_RUMBLE_PART_INDEX 0xffff
struct ItemRumbleCommand {
    unsigned short code;
    char pad_2[2];
    unsigned short kind;
    unsigned short priority;
    // ITEM_RUMBLE_PART_INDEX doubles as the index, always out of bounds
    unsigned short point;
};

// ITEM_COMMAND_ACTOR, for an actor_take of the unit (actor/actor.h)
struct ItemActorCommand {
    unsigned short code;
    unsigned short script;
    unsigned short argument;
    char pad_6[2];
};

void item_command_fade(struct ItemFadeCommand **at);
// multiply Unit.alpha by player_alpha_kept if a CHAR_RYU carries the unit,
// unless world_paused
void item_command_fade_on_ryu(struct ItemBareCommand **at);
// change the parts of a unit that has a model
void item_command_parts(struct ItemPartsCommand **at);
// start or fade the unit's posed after-image
void item_command_afterimage(struct ItemAfterimageCommand **at);
void item_command_effect(struct ItemEffectCommand **at);
void item_command_sound(struct ItemSoundCommand **at);
// ask for the camera shake numbered value, from the unit's position
void item_command_shake_camera(struct ItemValueCommand **at);
void item_command_rumble(struct ItemRumbleCommand **at);
void item_command_actor(struct ItemActorCommand **at);

#endif
