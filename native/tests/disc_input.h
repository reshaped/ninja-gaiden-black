#pragma once
#include <cstdint>
#include <xinput.h>
#include "app/draws.h"
#include "app/session.h"
#include "math/vector.h"

// Watch every session of this process. Without a call the tests' checks of each
// draw and turn do not run.
void watch_session();
// Say how many commands the fullest frame so far had.
void report_commands();
// Take every call back, as in the app.
void unwatch_session();
// Called after each turn.
extern void (*observe_turn)();
// What the game has drawn so far.
struct SubmittedDraws {
    // Strips and their indices, but for those of a mirror and a shadow buffer.
    unsigned strips, indices;
    // Strips that filled the focus unit's shadow buffer.
    unsigned focus_strips, focus_indices;
    // Quads on the screen with a texture, without one and with only a color.
    unsigned quads, panels, tints;
};
const SubmittedDraws &submitted();
unsigned submitted_strips();
// Called for each strip not drawn as part of a shadow, with the device as it
// stands.
extern void (*observe_strip)();
// Strips drawn so far into the texture of a mirror. submitted_strips leaves
// them out.
unsigned submitted_mirrored_strips();
// Strips drawn so far into the shadow buffer a stage fills with casters, and
// strips drawn where that shadow falls.
struct StageShadow {
    unsigned casters, receivers;
};
StageShadow stage_shadow();
// Draws submitted without indices so far, by D3DPT_ type.
unsigned submitted_draws(unsigned type);
void check_controls();
void check_flash_start();
// Follow the turns from New Game's end to the first of play. The caller has
// just seen the game ask for play.
void check_play_start();
// Check the stage that map_change has built, at the chapter's prompt.
void check_stage_start();
// Follow the opening movie to its end, or skip it if it was watched before.
void check_opening_movie();
void check_trail(bool replay);
void check_encounter(bool combo);
// Hand the first fight to the player, in the window that waits for it.
void play_from_fight();
// Two taps of the throw there, and throws that are not two taps.
void check_flash_step();
void check_flash_unused();
void check_flash_air();
void check_flash_charge();
void check_flash_jump();
void check_flash_camera();
void check_flash_ink();
// Some of them on video, for a person to look at.
void record_flash_step();
void check_crossing();
void check_fortress();
void check_save_point();
// Save there, then go on from that save in a process of its own. A refused
// write must leave the save as it was, and the next process saves over it.
void check_save();
void check_continue();
void check_stale_continue();
void check_refused_save();
void check_save_over();
// A test of the link between two maps, chosen by its option. See disc_link.h.
extern void (*link_run)();
void check_inventory();
void check_options();
void check_soft_reset();
void spoil_image_bank();
void check_restarted(int from, unsigned held);
// Leave the title alone until its demos start over, then press Start in each.
void check_attract();
// Press Start while the first demo loads, and leave the rest of the loop out.
extern bool attract_start_in_wait;
void check_movement();
// Lose the first encounter, take the prompt's Retry and play again. `start` is
// where New Game first handed over the player.
void check_retry(const Vector &start);
// Lose it again, take Quit instead and go through the title to the main menu.
void check_quit();
// Tilt the stick toward a point on the ground, as the live camera sees it.
XINPUT_GAMEPAD toward(float x, float z);

constexpr int16_t test_stick(int direction)
{
    const int offset = direction < 0 ? -0x3000 : direction > 0 ? 0x3000 : 0;
    return static_cast<int16_t>(offset + 128 * direction);
}

inline XINPUT_GAMEPAD test_sample(int forward, int right, bool jump)
{
    XINPUT_GAMEPAD sample{};
    sample.sThumbLX = test_stick(right);
    sample.sThumbLY = test_stick(forward);
    sample.bAnalogButtons[0] = jump ? 255 : 0; // A
    return sample;
}
