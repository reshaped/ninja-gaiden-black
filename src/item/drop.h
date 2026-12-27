// essence from defeated enemies and scripted events restores health or points,
// or pays out money. charging draws it into the weapon in slot 0
#ifndef ITEM_DROP_H
#define ITEM_DROP_H
#include "math/matrix.h"
#include "math/vector.h"
#include "render/vertex_draw.h"

struct ModelNode;
struct Unit;

#define DROPS 30

#define DROP_PAST_POINTS 5 // trail history
// segments between consecutive samples
#define DROP_TRAIL_SPAN_SEGMENTS 2
// one vertex pair per segment start
#define DROP_TRAIL_PAIRS (DROP_PAST_POINTS * DROP_TRAIL_SPAN_SEGMENTS)

enum {
    DROP_HEALTH,
    DROP_POINTS, // CharacterInfo.points
    DROP_MONEY,
    DROP_KINDS
};

// states 3 and 4 are unused
enum DropState {
    DROP_FREE,
    DROP_THROWN, // first half-second of flight
    DROP_SLOWING, // next half-second, homing enabled
    DROP_HOVERING = 5, // rises in place
    DROP_HOMING, // turns toward the player
    DROP_CLOSING, // turn faster until pickup
    DROP_PULLED, // fly to slot 0
    DROP_FADING
};

struct Drop {
    EffectVertex trail[2 * DROP_TRAIL_PAIRS];
    VertexDraw trail_draw;
    char pad_2a8[8];
    Matrix matrix; // travel along z while homing or closing
    Vector position;
    Vector target; // player point 0 or the drop's hover origin
    Vector past[DROP_PAST_POINTS]; // newest first
    // displacement per step while thrown, slowing, homing or closing
    Vector velocity;
    float opacity; // 0 to 1
    float body_opacity; // body alpha times opacity, always 0
    float roll; // head rotation on screen, in radians
    float growth; // 0 to 1
    float size; // half-width
    // trail half-width relative to drop width
    float trail_width;
    // count only steps with the player enabled. reset on final approach
    unsigned int age;
    int unk_38c; // nothing reads it
    // steps since launch or start of final approach
    unsigned int steps;
    struct ModelNode *head; // in LOADED_MODEL's list, or null
    struct ModelNode *body;
    unsigned short amount;
    unsigned short head_mesh;
    unsigned char kind;
    unsigned char state; // a DropState
    char pad_3a2[14];
};

// minimum amounts for levels 1 and 2. smaller drops use level 0. level sets the
// size except for DROP_POINTS
struct DropLevels {
    // unused upper bounds
    unsigned short level_0_most;
    unsigned short level_1_most;
    unsigned short level_2_from;
    unsigned short level_1_from;
};

extern struct Drop drops[DROPS];
extern struct DropLevels drop_levels[DROP_KINDS];
// block new pulls until EFFECT_CHARGE_FULL ends
extern int player_charge_filled;

// release every drop and remove its nodes
void drops_clear(void);
// release drops but leave their nodes in LOADED_MODEL. end the pull and clear
// player_charge_filled
void drops_reset(void);
// clear drop storage, bind ripple textures and call drops_reset. one missing
// texture disables every ripple
void drops_and_ripples_reset(void);
// credit all drops through player_pickup_add and release them
void drops_collect_all(void);
// release the drop and remove its nodes
void drop_clear(struct Drop *drop);

// launch within 67.5 degrees of vertical. steep drops stay within 30 degrees
// and can travel twice as fast. skip zero amounts and full pools
void drop_scatter(const Vector *point, unsigned short amount,
                  unsigned char kind, unsigned char steep);
// @hack link: inlining this wrapper preserves code generation for drop_scatter
// and its callers
inline void drop_scatter_wrapped(const Vector *point, unsigned short amount,
                                 unsigned char kind, unsigned char steep)
{
    drop_scatter(point, amount, kind, steep);
}

// update drops while the player unit exists. charging pulls drops for a sixth
// of a second before player_charge_raise spends them
void drops_step(void);
// if distortion_new fails, skip the current trail and all later drops
void drops_queue(void);
// start homing at any range if the player unit exists
void drops_home(void);

// roll for at most one drop per character. player health, points and the hit
// affect the odds and amount. skip uncounted defeats in MODE_MISSION_PLAY
void unit_drop(struct Unit *unit);
// credit a character's money directly and roll separately for health and points
void unit_rewards_give(struct Unit *unit);
// launch from an object's position or another unit's focus part
void unit_drop_health_steep(struct Unit *unit, unsigned short amount);
void unit_drop_points_steep(struct Unit *unit, unsigned short amount);
void unit_drop_money_steep(struct Unit *unit, unsigned short amount);
// apply the equipped pickup multiplier before crediting the reward
void player_pickup_add(unsigned short amount, unsigned char kind);
// money adds one charge level and pays a fraction of its value. health and
// points add two levels each. return 1 if the gain fills the weapon to its
// limit (item_level_word), 0 otherwise
int player_charge_raise(unsigned short amount, unsigned char kind);

#endif
