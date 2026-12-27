#include "view.h"
#include "landing.h"
#include "numbers.h"
#include "camera/rig.h"
#include "camera/view.h"
#include "collision/probe.h"
#include "math/transform.h"
#include "render/graphics.h"
#include "screen/overlay.h"
#include "unit/part.h"
#include "unit/unit.h"
#include <algorithm>
#include <cmath>

namespace ngb::flash
{
namespace
{
// With an opponent the game draws its view to the middle between the two, and
// leaves it alone once it is nearly there. So the shot ends this many metres
// from the middle or less, and the view has nothing to do once he is seen.
constexpr float middle_slack = .5F;
// The room about its eye that a shot settles for in a narrow place. The game
// itself keeps the first of these.
constexpr float narrow_rooms[] = {.2F, .1F};

// The rig's own easing takes the eye this far off the way of a shot, and a
// corner beside its line must not come into the picture by that.
constexpr float sight_room = .12F;
// The rig eases the other end of the sight line too.
constexpr float target_room = .05F;

// As the press left it, but for the way. Where the camera is follows from this
// and an age alone.
struct Shot {
    Vector chest; // his, about which the camera turns
    // Of his feet. It is kept up with the opponent, and with his own fall.
    Vector way;
    // Where the game kept him, and how far above that he comes back at most.
    float height, climb;
    bool aloft;
    bool fixed_eye; // follow a drop by pitching down from the same place
    Vector slide; // of the camera besides, on the level
    Vector eye, target; // of the rig
    // Two more points by which the game eases the target. Left behind, they
    // would draw the view back once the shot ends.
    Vector held_target, aim_goal;
    Matrix view;
    // The opponent he lands behind, if there is one, which way he faced, and
    // the way from him to the landing.
    std::optional<Foe> foe;
    float foe_heading;
    Vector beside;
    ShotChoice choice;
    bool turns; // a held stick would mean something else at its end
};
thread_local Shot shot;

struct Look {
    Vector eye, target;
};

CameraRig &rig()
{
    return camera_system.rigs[camera_system.current];
}

float heading(const Unit &unit)
{
    const auto &front = unit.matrices[0];
    return std::atan2(front._31, front._33);
}

Vector turned(const Vector &way, float by)
{
    const float sine = std::sin(by), cosine = std::cos(by);
    return {way.x * cosine + way.z * sine, way.y, way.z * cosine - way.x * sine,
            0};
}

// Who stands there.
std::optional<Foe> foe_at(const Place &place)
{
    for (int i = 1; i < UNITS; ++i) {
        const auto &unit = units[i];
        const auto &at = unit.positions[0];
        if (unit.family == UNIT_CHARACTER && at.x == place.x &&
            at.y == place.y && at.z == place.z) {
            return Foe{i, unit.record, unit.kind, unit.number};
        }
    }
    return {};
}

// The opponent goes on while the player is away, and the place behind him is
// looked for again as the player is put down. It goes and turns with him.
void follow_foe()
{
    if (!shot.foe || !foe_is_same(*shot.foe)) {
        return;
    }
    const auto &foe = units[shot.foe->unit];
    const auto beside = turned(shot.beside, heading(foe) - shot.foe_heading);
    shot.way.x = foe.positions[0].x + beside.x - shot.chest.x;
    shot.way.z = foe.positions[0].z + beside.z - shot.chest.z;
}

// On the step of the press a jump still moves him. He comes back as low as that
// takes him, and never higher than he was to.
void follow_fall()
{
    if (shot.aloft) {
        shot.way.y =
            (std::min)(shot.climb, units[0].positions[0].y - shot.height);
    }
}

// How far along the shot is at an age, from 0 to 1, with no speed and no push
// at either end. It is all the way there on the last step before he is.
float gone_at(int age)
{
    const float part = float(age + 1) / float(placed_at);
    return part * part * part * (10 + part * (6 * part - 15));
}

// Where a point of the camera has gone. All of them go with him and turn about
// his chest, so that he stays where he is in the picture, but for the slide and
// the rise.
Vector carried(const Vector &from, float gone)
{
    const auto &choice = shot.choice;
    Vector to;
    vector_subtract(&to, &from, &shot.chest);
    to = turned(to, choice.turn * DEGREES_TO_RADIANS * gone);
    vector_scale(&to, &to, 1 + (choice.share - 1) * gone);
    return {shot.chest.x + (shot.way.x + shot.slide.x) * gone + to.x,
            shot.chest.y + (shot.way.y + choice.rise) * gone + to.y,
            shot.chest.z + (shot.way.z + shot.slide.z) * gone + to.z, 1};
}

Look look_at(float gone)
{
    return {shot.fixed_eye ? shot.eye : carried(shot.eye, gone),
            carried(shot.target, gone)};
}

Matrix view_of(const Look &look)
{
    Matrix view;
    matrix_look_at(&view, &look.eye, &look.target, 0);
    return view;
}

// Where a point is in a picture. The edges are at 1, across and up, for what is
// in front of the eye.
struct Spot {
    float across, up;
    float ahead; // metres in front of the eye
    bool within(float part, float least) const
    {
        return ahead >= least && std::fabs(across) < part &&
               std::fabs(up) < part;
    }
};

Spot spot(const Matrix &view, const Vector &at)
{
    Vector seen;
    matrix_transform_point(&view, &seen.x, &at.x);
    const float edge = seen.z * std::tan(camera.view_angle / 2);
    return {seen.x / (edge * screen_aspect()), seen.y / edge, seen.z};
}

Vector over(const Place &feet, float height)
{
    return {feet.x, feet.y + height, feet.z, 1};
}

// From where the shot would end to within reach of the middle.
Vector slide_for(const Look &look)
{
    if (!shot.foe) {
        return {};
    }
    Vector foe;
    unit_focus_point(&foe, shot.foe->unit);
    const auto &his = camera_system.view.point;
    Vector to = {(his.x + shot.way.x + foe.x) / 2 - look.target.x, 0,
                 (his.z + shot.way.z + foe.z) / 2 - look.target.z, 0};
    const float length = vector_length(&to);
    vector_scale(&to, &to,
                 length > middle_slack ? 1 - middle_slack / length : 0);
    return to;
}

// How far the camera must rise to have his head no higher than that in this
// picture.
float rise_for(const Look &look, const Vector &head, float most)
{
    const auto view = view_of(look);
    const auto at = spot(view, head);
    if (at.ahead <= 0) {
        return 0;
    }
    // In metres for each one in front of the eye. A metre of rise takes him
    // down by _22 and nearer by _23.
    const float half = std::tan(camera.view_angle / 2);
    return std::clamp((at.up - most) * half * at.ahead /
                          (view._22 - most * half * view._23),
                      0.F, rise_most);
}

bool eye_fits(const Look &look, float room)
{
    auto eye = look.eye;
    eye.w = room;
    return !probe_sphere_any_sight(&eye.x);
}

// How much room the shot needs about its eye. Where the game has it nearer to a
// wall than shot_room, every way would begin too near. So then it may go on as
// near as it stands.
float room_needed()
{
    const auto here = look_at(0);
    float needed = shot_room;
    for (const float room : narrow_rooms) {
        if (eye_fits(here, needed)) {
            break;
        }
        needed = room;
    }
    return needed;
}

// Whether the stage leaves the camera this way. The end is the likeliest to be
// in it.
bool shot_clear(float room)
{
    for (int age = placed_at - 1; age >= 0; --age) {
        const auto look = look_at(gone_at(age));
        Vector target = look.target;
        target.w = target_room;
        if (!eye_fits(look, room) || probe_sphere_any_sight(&target.x)) {
            return false;
        }
        const auto view = view_of(look);
        constexpr float off[][2] = {{0, 0},
                                    {sight_room, 0},
                                    {-sight_room, 0},
                                    {0, sight_room},
                                    {0, -sight_room}};
        for (const auto &[side, up] : off) {
            const Vector eye = {look.eye.x + view._11 * side, look.eye.y + up,
                                look.eye.z + view._31 * side, 1};
            if (probe_segment_any_sight(&look.target.x, &eye.x)) {
                return false;
            }
        }
    }
    return true;
}

// A steep drop can take the eye through the floor. Try looking down
// over the same stretch of ground while he is away.
bool pitch_down(const Place &feet, float room)
{
    const auto chest = over(feet, chest_height);
    const auto head = over(feet, head_height);
    if (probe_segment_any_sight(&shot.eye.x, &chest.x)) {
        return false;
    }
    Vector look, toward;
    vector_subtract(&look, &shot.target, &shot.eye);
    vector_subtract(&toward, &chest, &shot.eye);
    const float forward = look.x * toward.x + look.z * toward.z;
    if (forward <= 0) {
        return false;
    }
    // Keep the horizontal aim. At chest depth the new sight line should
    // pass through chest height.
    const float scale = (look.x * look.x + look.z * look.z) / forward;
    shot.way = {0, toward.y * scale - look.y, 0, 0};
    shot.slide = {};
    shot.choice = {true, true, 0, 1, 0};
    shot.fixed_eye = true;
    const auto view = view_of(look_at(1));
    return spot(view, chest).within(picture_inside, frame_ahead) &&
           spot(view, head).within(picture_inside, frame_ahead) &&
           shot_clear(room);
}

// Whether its last picture shows both of them, side by side.
bool shot_frames(const Place &feet, const Place &foe)
{
    const auto look = look_at(1);
    const auto view = view_of(look);
    const auto chest = over(feet, chest_height),
               other = over(foe, chest_height);
    const auto his = spot(view, chest), its = spot(view, other);
    return his.within(frame_inside, frame_ahead) &&
           its.within(frame_inside, frame_ahead) &&
           std::fabs(his.across - its.across) >= frame_apart &&
           !probe_segment_any_sight(&look.eye.x, &chest.x) &&
           !probe_segment_any_sight(&look.eye.x, &other.x);
}
} // namespace

bool view_follows()
{
    return camera_rig_is_used(camera_system.current) &&
           rig().mode == CAMERA_MODE_FOLLOW && !rig().request_pending &&
           !camera_system.subject.unit;
}

bool view_shot_plan(const Place &from, const Landing &to, const Place *foe,
                    float head, float climb)
{
    const auto &now = rig();
    const Place feet = {to.at.x, head - head_height, to.at.z};
    // Off the ground the game keeps the place of his middle, so go by his feet.
    const float left = feet_under(from.y);
    shot = {};
    shot.chest = {from.x, left + chest_height, from.z, 1};
    shot.way = {to.at.x - from.x, feet.y - left, to.at.z - from.z, 0};
    shot.height = from.y;
    shot.climb = shot.way.y;
    shot.aloft = !to.grounded;
    shot.eye = now.pose.eye;
    shot.target = now.pose.target;
    shot.held_target = now.modes.held_target;
    shot.aim_goal = now.modes.aim_goal;
    shot.view = camera_matrices.view;
    if (foe && to.at_foe()) {
        shot.foe = foe_at(*foe);
    }
    if (shot.foe) {
        shot.foe_heading = heading(units[shot.foe->unit]);
        shot.beside = {to.at.x - foe->x, 0, to.at.z - foe->z, 0};
    }
    const float distance = vector_distance(&shot.eye, &shot.chest);
    const float room = room_needed();
    ShotChoice first{};
    for (const float share : shot_shares) {
        if (share < 1 && distance * share < shot_least) {
            break;
        }
        for (const float turn : shot_turns) {
            auto &choice = shot.choice;
            choice = {true, true, turn, share, 0};
            shot.slide = {};
            shot.slide = slide_for(look_at(1));
            // The game's camera follows only a part of the climb.
            choice.rise =
                (std::max)(rise_for(look_at(1), over(feet, head_height),
                                    head_most),
                           rise_for(look_at(1), over(feet, head_height + climb),
                                    head_top));
            if (!shot_clear(room)) {
                continue;
            }
            choice.frames = !foe || shot_frames(feet, *foe);
            if (choice.frames) {
                shot.turns = turn != 0;
                return true;
            }
            if (!first.clear) {
                first = choice;
            }
        }
    }
    if (!first.clear && !foe && to.grounded && shot.way.y < 0 &&
        pitch_down(feet, room)) {
        return true;
    }
    // The opponent out of the picture is still better than a cut.
    shot.choice = first;
    shot.slide = {};
    shot.slide = slide_for(look_at(1));
    shot.turns = first.turn != 0;
    return first.clear;
}

void view_shot_fly(Vector &point, int age)
{
    // From then on he is there himself, and the camera follows him.
    if (age >= placed_at) {
        return;
    }
    follow_foe();
    follow_fall();
    const float gone = gone_at(age);
    const auto look = look_at(gone);
    auto &now = rig();
    // The rig eases its pose to its goal, and both by where they were. Move all
    // four, or it would brake.
    for (auto *pose :
         {&now.pose, &now.goal, &now.pose_before, &now.goal_before}) {
        vector_copy3(&pose->eye, &look.eye);
        vector_copy3(&pose->target, &look.target);
    }
    const auto held = carried(shot.held_target, gone);
    const auto aim = carried(shot.aim_goal, gone);
    vector_copy3(&now.modes.held_target, &held);
    vector_copy3(&now.modes.aim_goal, &aim);
    point.x += shot.way.x * gone;
    point.y += (shot.way.y + shot.choice.rise) * gone;
    point.z += shot.way.z * gone;
}

const ShotChoice &view_shot_choice()
{
    return shot.choice;
}

void view_keep_stick(int age)
{
    shot.turns |= view_cut();
    if (shot.turns && age < held_stick_until) {
        // The game keeps the view before each cut of its own like this, and
        // reads a held stick by it for half a second.
        kept_view_matrix.kept = 1;
        kept_view_matrix.matrix = shot.view;
    }
}

bool view_holds(const Place &feet)
{
    const auto &view = camera_matrices.view;
    return spot(view, over(feet, chest_height))
               .within(picture_inside, frame_ahead) &&
           spot(view, over(feet, head_height))
               .within(picture_inside, frame_ahead);
}

bool view_cut()
{
    return rig().cut;
}

void view_drop_trail()
{
    // The game sets it again as it draws the trail.
    screen_overlay.drawn_alpha = 0;
}

bool view_sees(const Place &feet)
{
    const auto &view = camera_matrices.view;
    const auto chest = over(feet, chest_height);
    return spot(view, camera_system.view.point).within(1, 0) &&
           spot(view, over(feet, head_height)).within(1, 0) &&
           (shot.choice.clear ||
            !probe_segment_any_sight(&camera.position.x, &chest.x));
}

void view_restart()
{
    camera_rig_request(camera_system.current, nullptr, CAMERA_MODE_START);
}
} // namespace ngb::flash
