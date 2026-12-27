// the player's charge, and the screen overlay it starts as it is spent

#include "character/move.h"
#include "effect/player_overlay.h"
#include "game/frame.h"
#include "render/graphics.h"
#include "screen/overlay.h"
#include "unit/unit.h"

// both charge moves build charge. only a release after CHARGE_SLOT can spend it
#define CHARGE_SLOT 0x44
#define CHARGE_OTHER_SLOT 0x4d
#define RELEASE_SLOT 0x4e

// the least charge that starts the overlay, and the most there is, in steps
#define CHARGE_LEAST 60.0F
#define CHARGE_MOST 240.0F

void player_overlay_start(void);

float player_overlay_charge = 0.0F; // in steps
// charging and release steps return before the fade timer advances
float player_overlay_shown_time = 0.0F;
int player_overlay_started = 0;

#define SHOWN_STEPS 6.0F
#define FADE_COUNT 10 // what screen_overlay_fade_out takes

void player_overlay_step(void)
{
    Unit *player = &units[0];
    if (unit_move_for_slot(player, CHARGE_OTHER_SLOT) == player->move ||
        unit_move_for_slot(player, CHARGE_SLOT) == player->move) {
        if (player_overlay_charge < CHARGE_MOST) {
            player_overlay_charge += frame_step;
        }
        return;
    }
    if (unit_move_for_slot(player, CHARGE_SLOT) == player->move_before_last &&
        unit_move_for_slot(player, RELEASE_SLOT) == player->move) {
        player_overlay_start();
        return;
    }
    if (player_overlay_started) {
        player_overlay_shown_time += frame_step;
        if (player_overlay_shown_time >= SHOWN_STEPS) {
            player_overlay_started = 0;
            player_overlay_shown_time = 0.0F;
            screen_overlay_fade_out(FADE_COUNT);
        }
    }
}

#define OVERLAY_EASE_FRAMES 2
// the zoom and alpha at CHARGE_LEAST, and what CHARGE_MOST adds to each
#define ZOOM_LEAST 0.99F
#define ZOOM_GAIN 0.09F
#define ALPHA_LEAST 0xa0
#define ALPHA_GAIN 80.0F

void player_overlay_start(void)
{
    if (player_overlay_charge < CHARGE_LEAST) {
        return;
    }
    float share = (player_overlay_charge - CHARGE_LEAST) *
                  (1.0F / (CHARGE_MOST - CHARGE_LEAST));
    float zoom = share * ZOOM_GAIN + ZOOM_LEAST;
    ScreenOverlayParams params;
    params.version = SCREEN_OVERLAY_PARAMS_VERSION;
    params.frames = OVERLAY_EASE_FRAMES;
    params.curve = EASE_LINE;
    params.alpha = SCREEN_OVERLAY_START_ALPHA;
    params.fade_delay = 0;
    params.blend = 0;
    // @bug logic: this starts nothing while SCREEN_CAPTURED is set, which isn't
    // tested here. what follows then changes the overlay that shows, if any,
    // and player_overlay_step fades it
    screen_overlay_start(SCREEN_OVERLAY_PLACE_ZOOMED_POINT, &params);
    screen_overlay.zoom_x = zoom;
    screen_overlay.zoom_y = zoom;
    screen_overlay.zoom_point_x = present_parameters.BackBufferWidth / 2;
    screen_overlay.zoom_point_y = present_parameters.BackBufferHeight / 2;
    screen_overlay.alpha = ALPHA_LEAST + (int)(share * ALPHA_GAIN);
    player_overlay_started = 1;
    player_overlay_charge = 0.0F;
}
