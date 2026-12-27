#pragma once

// Every number of Flash Step, in steps of play, which are sixtieths of a
// second. An age counts them from the one on which he leaves, which is age 0.
namespace ngb::flash
{
// The player is seen again at this age. The other ages follow it. To compare
// others, configure a build with -DNGB_FLASH_SHOWN_AT=10, 14 or 18.
#ifndef NGB_FLASH_SHOWN_AT
#define NGB_FLASH_SHOWN_AT 12
#endif
inline constexpr int shown_at = NGB_FLASH_SHOWN_AT;
// He is put down one step before, so that the game poses and settles him
// unseen.
inline constexpr int placed_at = shown_at - 1;
// The step is over, and the next one may leave. There is no longer pause after
// some of them, so that a button that is pressed on and on gives an even run.
inline constexpr int leaves_again_at = shown_at + 8;
// A press of the button that comes too early waits this long for a step on
// which he may leave. In the air more would answer it on the ground.
inline constexpr int waits_on_ground = 20, waits_aloft = 10;
// How long the ink shows once he leaves, and again once he is back.
inline constexpr int leave_ink_steps = 6, back_ink_steps = 8;
static_assert(leave_ink_steps <= placed_at,
              "The ink of leaving would break off as he is put down. Make "
              "leave_ink_steps shorter, or shown_at later.");
static_assert(shown_at + back_ink_steps <= leaves_again_at,
              "The ink of coming back would break off as the next step may "
              "leave. Make back_ink_steps shorter, or leaves_again_at later.");
inline constexpr float ink_strength = 1; // at most 1
inline constexpr float ink_near = .3F; // metres from the lens, clear up to here
inline constexpr int departure_cuts = 38, arrival_cuts = 28;
// The shares of their ink's time that the first cut to go and the last one
// take.
inline constexpr float departure_lives[] = {.6F, .9F},
                       arrival_lives[] = {.4F, 1};
// the game decrements this before each hit check, starting at placed_at
inline constexpr unsigned protected_steps = 3;
// A stick held since it aimed is read as let go up to here, so that he does not
// run off before the player sees where he is.
inline constexpr int held_stick_until = shown_at + 5;
// maximum drop from a jump while stepping across the floor
inline constexpr float ground_below_most = 4;

// The ways, in degrees, that the camera may turn about him on its way, and the
// shares of its distance that it may keep, in the order in which it tries them.
inline constexpr float shot_turns[] = {0, 20, -20, 40, -40, 60, -60, 90, -90};
inline constexpr float shot_shares[] = {1, .6F};
// It comes no nearer than this, and its eye needs this much room around it.
inline constexpr float shot_least = 2, shot_room = .3F;
// He and the opponent must end within this part of the picture's half, this
// part of it apart and this far in front of the eye.
inline constexpr float frame_inside = .8F, frame_apart = .15F,
                       frame_ahead = 1.5F;
// His head may end this high in the upper half, and be this high at the top of
// a jump that goes on. Or else the camera rises with him, at most so many
// metres.
inline constexpr float head_most = .7F, head_top = .9F, rise_most = 2;
// By how many metres a step his jump slows on each step on its way up. Its
// motion has that, and not the game's gravity. Measured in the first fight.
inline constexpr float jump_slows = .0185F;
// Metres above his feet.
inline constexpr float head_height = 1.8F, chest_height = 1;
// A camera that does not follow him must have him within this part of its
// picture, or the step is blocked.
inline constexpr float picture_inside = .85F;

// The stick's length, out of 127, that aims.
inline constexpr int aim_length = 38;
// Metres from here on. An opponent within this far on the flat and in height,
// and within this cosine of the aim, if there is one.
inline constexpr float foe_across = 5.5F, foe_height = .85F, foe_cone = .55F;
// What it costs him to be off the aim, or off the way the player faces.
inline constexpr float off_aim = 3, off_facing = 1.25F;
// What it costs him to stand on another floor than the player.
inline constexpr float off_floor = 2;
// If he cannot get to the best one he tries the next, up to so many.
inline constexpr int foes_most = 3;

// Behind an opponent: past his reach, straight behind and then to the sides.
inline constexpr float least_reach = .32F;
inline constexpr float behind_gaps[] = {.77F, .49F};
inline constexpr float behind_turns[] = {0, 28, -28, 56, -56}; // degrees
// All around him, once a straight walk has come this close to his reach.
inline constexpr float around_turns[] = {0,   30,  -30,  60,  -60,  90,
                                         -90, 120, -120, 150, -150, 180};
inline constexpr float hub_reach = .3F;
// Without one, the farthest free place this way.
inline constexpr float most_ahead = 3.5F, least_ahead = .75F;
// Small corrections for the edge of a platform. Keep the motion forward.
inline constexpr float slide_turns[] = {0, 15, -15};
// A shorter step would not read as one.
inline constexpr float least_way = .7F;
// If he comes back where he left, he looks at an opponent within this far.
inline constexpr float looks_across = 11;
// Where he was is no longer free: close by, all around.
inline constexpr float ring_ways[] = {.4F, .8F, 1.2F};
// Room to leave between him and any fighter's shapes.
inline constexpr float personal = .36F;
// His head is this far above the middle of the top sphere of his body.
inline constexpr float head_room = .46F;

// He crosses only what he could walk. His body is these spheres above the
// floor, and no two samples are farther apart than one of them reaches.
inline constexpr float sample_step = .2F, body_radius = .28F;
// From one sample to the next he asks this often about water, ways out and the
// places that events watch. Less of a corner than lies between two of these
// points can still go unseen.
inline constexpr int place_points = 4;
inline constexpr float body_heights[] = {.4F, .78F, 1.16F, 1.54F};
// In the air more of them go up to his head, this far apart.
inline constexpr float body_gap = .38F;
// How far below his feet the floor may be.
inline constexpr float most_above = 5.5F;
inline constexpr float floor_step = .35F; // between two samples
inline constexpr float floor_level = .5F; // the cosine of 60 degrees
// Where his own jump could take him he can step, too. A jump carries him this
// far on the level and lifts his feet this high, and he climbs onto a ledge
// that is this high over the floor he left. disc_flash_search has him do each,
// the ledge to a tenth of a metre.
inline constexpr float jump_across = 5, jump_rise = 1.4F, ledge_catch = 2.3F;
// He drops this far, which is as far as he may leave a jump over a floor.
inline constexpr float drop_most = most_above;
// He goes up, over and down again, as high as the floor that he goes to, or
// else at the first height that is free of those this far apart.
inline constexpr float lane_step = .5F;
// Two heights that are closer than this count as one.
inline constexpr float lanes_apart = .05F;
// So many floors on one line may ask for a way over at their own height.
inline constexpr int own_lanes_most = 1;
// The most floors, one over the other, that count at one place, and how far
// apart they are at least.
inline constexpr int floors_most = 6;
inline constexpr float floors_apart = .1F;
// What a place costs that is a metre short of most_ahead, or a metre past it, a
// degree off the way that he wants, or a metre over or under him.
inline constexpr float short_cost = 1, far_cost = .4F, side_cost = .1F,
                       rise_cost = .2F, drop_cost = .25F;
// And if it is at the foot of a ledge where he could stand, or past it. Whoever
// pushes toward a ledge wants to be on it.
inline constexpr float passed_cost = 3;
// A jump has to gain him this much over a walk.
inline constexpr float jump_cost = .3F;
// The floor must lie under him at his centre and all around it.
inline constexpr int footing_rings = 2;
inline constexpr float footing_step = .125F;
// a full-speed chain is quieter after the first snap
inline constexpr double cue_decibels = -6, repeat_cut = 4;
inline constexpr int cue_recovery = 45;
static_assert(cue_recovery > leaves_again_at);
// keep the sound audible in both ears
inline constexpr float most_side = .85F;
// pan the whistle partway toward the landing
inline constexpr float lean_from = .2F, lean_to = .8F, lean_most = .38F;
// A picture in which the game changes its rate can last a blank longer than its
// steps. A gap of one blank in a sound would be heard, and one blank more at
// the start of a pause is not.
inline constexpr int spare_blanks = 1;
// How long they take to fall silent, or to come back after a pause, in frames
// of the mix. This is 5 milliseconds. A sudden end is a click.
inline constexpr int fade_frames = 240;
// More areas than this are taken as unknown, and then every step is refused. No
// map of the disc has as many, which source_disc checks.
inline constexpr int areas_most = 384;
// More probes end the plan, and then he comes back where he left. Out of a jump
// it may have more, by the heights at which it asks about his body.
inline constexpr int probes_most = 6000;
// So do more tests of a point against an event's place, a way out or water. On
// nine maps of the disc a search took 4489 probes and 46744 tests at most, and
// 9.8 milliseconds of a busy M-series Mac, where a step has 16.7. Nothing says
// that one which uses up both is as quick.
inline constexpr int area_tests_most = 100000;
// It stops looking for jumps when it has used this part of either.
inline constexpr float jumps_part = .67F;
} // namespace ngb::flash
