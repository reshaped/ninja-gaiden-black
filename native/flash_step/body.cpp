#include "body.h"
#include "air.h"
#include "numbers.h"
#include "character/actions.h"
#include "character/arc.h"
#include "character/info.h"
#include "character/move.h"
#include "character/query.h"
#include "character/spaces.h"
#include "character/state.h"
#include "contact/mark.h"
#include "contact/settle.h"
#include "contact/strike.h"
#include "effect/effect.h"
#include "event/actions.h"
#include "game/mode_files.h"
#include "game/pads.h"
#include "game/play.h"
#include "game/world.h"
#include "item/table.h"
#include "item/unit.h"
#include "map/link.h"
#include "map/map.h"
#include "map/play.h"
#include "map/request.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "model/cloth.h"
#include "motion/motion.h"
#include "particle/list.h"
#include "particle/particle.h"
#include "save/saved_game.h"
#include "scene/scene.h"
#include "unit/kinds.h"
#include "unit/unit.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <optional>
#include <utility>

namespace ngb::flash
{
namespace
{
Unit &player = units[0];

CharacterState &state()
{
    return character_states[player.record];
}

const CharacterInfo &info()
{
    return character_infos[player.record];
}

// Call f for him and for all that he carries, directly or by way of another.
template <class F> void each_carried(F f)
{
    for (int i = 0; i < UNITS; ++i) {
        if (units[i].family == UNIT_NO_FAMILY) {
            continue;
        }
        int top = i;
        for (int links = 0; top && links < UNITS; ++links) {
            if (units[top].carrier >= UNITS) {
                break;
            }
            top = units[top].carrier;
        }
        if (!top) {
            f(units[i]);
        }
    }
}

// Which unit was in a place of `units`. The game uses the places again.
struct Known {
    unsigned char family, record, number;
    unsigned short kind;
    explicit Known(const Unit &unit)
        : family(unit.family), record(unit.record), number(unit.number),
          kind(unit.kind)
    {
    }
    bool operator==(const Known &) const = default;
};
// Keep the flags from the first time each unit was hidden. A dropped unit
// no longer inherits its carrier's flags. Another occupant owes us nothing.
struct Hidden {
    Known who;
    unsigned char shown, muted;

    bool matches(const Unit &unit) const
    {
        return !unit.fresh && who == Known(unit);
    }
};
thread_local std::array<std::optional<Hidden>, UNITS> hidden;

void restore(size_t i)
{
    auto &unit = units[i];
    if (hidden[i] && hidden[i]->matches(unit)) {
        if (!unit.shown) {
            unit.shown = hidden[i]->shown;
        }
        if (unit.sounds_and_effects_off) {
            unit.sounds_and_effects_off = hidden[i]->muted;
        }
    }
    hidden[i].reset();
}

// The game counts these on every step of his, with a move or without one.
constexpr unsigned short CharacterState::*move_counts[] = {
    &CharacterState::move_steps,
    &CharacterState::class_steps,
    &CharacterState::action_steps,
    &CharacterState::start_steps,
    &CharacterState::move_timed_steps,
    &CharacterState::motion_held_steps,
    &CharacterState::chain_open_steps,
    &CharacterState::chain_closed_steps,
    &CharacterState::chain_open_steps_kept,
    &CharacterState::chain_idle_steps};

// A charge of the sword, a jump or a fall, as it was on the turn on which he
// left. It stands still while he is away, and then it goes on from here. Its
// class, its actions, its motion and where his limbs are stay with him, since
// nothing changes them for one who has no move and is not solid. It holds
// numbers alone, and body_is_player tells before each use whose they are.
struct KeptMove {
    // Of this step and of the two before it. The end of a charge asks which
    // move was the last but one.
    std::array<unsigned short, 3> moves = std::to_array(player.move_by_age);
    std::array<unsigned char, 3> subclasses =
        std::to_array(player.move_subclass_by_age);
    std::array<Vector, 3> velocities = std::to_array(player.velocities);
    float rate = player.motion_rate;
    unsigned char motion_state = player.motion_state,
                  motion_seen = state().decision.snapshot.unit_motion_state,
                  mark = player.motion_mark;
    char due = player.move_due;
    short blend_left = motions[0].blend_left;
    std::array<unsigned short, std::size(move_counts)> counts{};
    unsigned short recent_steps = state().decision.recent_moves[0].steps;
    ChainCounts chain = state().chain;
    unsigned short charge_steps = saved_game.charge_steps;

    KeptMove()
    {
        for (size_t i = 0; i < counts.size(); ++i) {
            counts[i] = state().*move_counts[i];
        }
    }
};
thread_local std::optional<KeptMove> kept_move;

// Past both of the steps on which a charge rises, so that the game neither
// raises it nor counts on. It counts no charge this far.
constexpr unsigned short charge_stands_still = 0xffff;

// The game's own switch for one that nothing moves, pushes or settles.
void set_solid(bool solid)
{
    character_infos[player.record].solid = solid;
}

// Ask every step while he is away. The task that plays the motions goes on for
// one without a move, so its clock, its blend and its next round must stop
// here. All else of the game's leaves him alone.
void hold_move_still()
{
    player.motion_state = UNIT_MOTION_ENDED;
    player.motion_rate = 0;
    player.move_due = 0;
    // The task takes one off each step.
    motions[0].blend_left = kept_move->blend_left;
    // It sets this again by itself at the end of a motion that goes round.
    motions[0].restart = 0;
}

// What the game itself has done to his charge since he left stays done.
void let_charge_go_on(const KeptMove &his)
{
    if (saved_game.charge_steps == charge_stands_still) {
        saved_game.charge_steps = his.charge_steps;
    }
}

// Give him back the move that he left in, at the point where it stood still.
void give_move_back()
{
    const auto his = *std::exchange(kept_move, {});
    set_solid(true);
    let_charge_go_on(his);
    std::ranges::copy(his.moves, player.move_by_age);
    std::ranges::copy(his.subclasses, player.move_subclass_by_age);
    std::ranges::copy(his.velocities, player.velocities);
    player.motion_rate = his.rate;
    player.motion_state = his.motion_state;
    player.motion_mark = his.mark;
    player.move_due = his.due;
    motions[0].blend_left = his.blend_left;
    auto &s = state();
    s.decision.snapshot.unit_motion_state = his.motion_seen;
    for (size_t i = 0; i < his.counts.size(); ++i) {
        s.*move_counts[i] = his.counts[i];
    }
    s.decision.recent_moves[0].steps = his.recent_steps;
    s.chain = his.chain;
}

// The move that he left in is over. He gets another one, or has it already.
void drop_kept_move()
{
    if (const auto his = std::exchange(kept_move, {})) {
        set_solid(true);
        let_charge_go_on(*his);
    }
}

// Which way he faces on the flat, in radians.
float yaw()
{
    const auto &matrix = player.matrices[0];
    return std::atan2(matrix._31, matrix._33);
}

// He turned by so much, and the way that he moves turns with him.
void turn_travel(float turned)
{
    const float sine = std::sin(turned), cosine = std::cos(turned);
    const auto turn = [&](Vector &way) {
        const float x = way.x, z = way.z;
        way.x = x * cosine + z * sine;
        way.z = z * cosine - x * sine;
    };
    auto &s = state();
    // A jump turns back to the first of these on each step.
    for (auto *way : {&s.direction, &s.pull, &s.velocity, &s.action_travel,
                      &s.smoothed_travel}) {
        turn(*way);
    }
    for (auto &velocity : kept_move->velocities) {
        turn(velocity);
    }
}

// The newest attack, jump or throw since he left, or 0. The game gets it on the
// step that shows him.
thread_local int kept_key;

// The first press of this step in the queue, or its tail if there is none. The
// open event counts from 1 on the step of the newest press, and 0 lie between
// two of one step.
int first_of_step(const PadQueue &queue)
{
    int at = queue.tail;
    for (int gap = queue.events[at].steps - 1; !gap && at != queue.head;
         gap = queue.events[at].steps) {
        at = (at + PAD_QUEUE_EVENTS - 1) % PAD_QUEUE_EVENTS;
    }
    return at;
}

// Ask as he leaves, while he is away and as he is shown.
void keep_newest_press()
{
    const auto &queue = play_pads[state().pad].queue;
    for (int at = first_of_step(queue); at != queue.tail;
         at = (at + 1) % PAD_QUEUE_EVENTS) {
        const int key = queue.events[at].key;
        switch (key) {
        case PAD_KEY_SPECIAL_ATTACK:
        case PAD_KEY_JUMP:
        case PAD_KEY_ATTACK:
        case PAD_KEY_PROJECTILE:
            kept_key = key;
            break;
        case PAD_KEY_NINPO:
            // It is the last key, and its two buttons mean neither of their
            // own.
            kept_key = 0;
            break;
        }
    }
}

// Events ask the pad itself for the presses of its last few steps, in two
// places. The condition player_pad_button_test looks for a button near a thing,
// so one that he pressed while he was away would use what he comes back beside,
// however old the press is. The action action_pad_button_wait goes on when a
// button is pressed or its time is up. A press while he is away is meant for
// him, so it ends no such wait either, and the player has to press again. The
// pad must remember none of them. The game may have another pad by then, so
// this is for all.
void hide_presses(bool hide)
{
    for (int port = 0; port < PAD_PORTS; ++port) {
        pads[port].press.steps = hide ? 0 : PAD_PRESS_STEPS;
        pads[port].press.clear = 1;
    }
}

// unit_move_clear writes just these five fields. Nothing else runs during
// the contact query.
struct WithoutMove {
    CharacterState &s = state();
    const unsigned short move = player.move;
    const unsigned char move_class = player.move_class,
                        subclass = player.move_subclass;
    const decltype(s.action) action = s.action, next = s.action_next;

    WithoutMove()
    {
        matrix_push(&matrix_base);
        unit_move_clear(0, move_class);
    }
    ~WithoutMove()
    {
        matrix_pop(1);
        player.move = move;
        player.move_class = move_class;
        player.move_subclass = subclass;
        s.action = action;
        s.action_next = next;
    }
};

// Its move comes from its own file, and what it sends out stays longer than
// that. The game itself allows no menu while any of it is there.
bool casts()
{
    if (motion_key_set_source(0) == MOTION_SOURCE_SLOT_2) {
        return true;
    }
    for (int i = 0; i < UNITS; ++i) {
        if (units[i].family == UNIT_ITEM && !item_unit_first_owner(i) &&
            units[i].kind < ITEM_NONE) {
            const auto *item = item_for(units[i].kind);
            if (item && ITEM_CATEGORY_BLOCKS_PAUSE(item->category)) {
                return true;
            }
        }
    }
    return false;
}

// Whether anything of his could touch another unit if he had no move. Take the
// move away, look, and put it back. Nothing runs in between. His weapon does
// not count. The game takes it back on the step that ends his move, before it
// looks for contacts.
bool solid_without_move()
{
    WithoutMove query;
    bool found = false;
    each_carried([&](Unit &unit) {
        for (int list = 0; list < CONTACT_LISTS; ++list) {
            Vector point;
            found |= unit.file && unit.family != UNIT_ITEM &&
                     unit_contact_ops(&unit, list) &&
                     unit_mark_points(list, &unit, 1, &point, nullptr);
        }
    });
    return found;
}

// Give him the first move of standing, or of falling.
void rest()
{
    unit_move_start(0, unit_class_first_move(&player, player.move_class));
}

// The streaks that fly out of his sword as he charges, and the bursts around
// him as the charge rises. The game leaves each where it began, so they come
// along.
void move_charge_sparks(const Vector &from, const Vector &to)
{
    const auto shift = [&](Vector &at) {
        at.x += to.x - from.x;
        at.y += to.y - from.y;
        at.z += to.z - from.z;
    };
    for (auto *spark = trail_particles->first; spark; spark = spark->next) {
        if (spark->kind == EFFECT_STREAKS &&
            (spark->mesh == EFFECT_STREAKS_CHARGE_RISING ||
             spark->mesh == EFFECT_STREAKS_CHARGE_FULL)) {
            shift(spark->position);
            shift(spark->last_position);
            std::ranges::for_each(spark->trail, shift);
        }
    }
    for (auto &effect : effects) {
        if (effect.kind == EFFECT_IMPACT && effect.unit == &player) {
            shift(effect.position);
        }
    }
}

} // namespace

bool body_is_player()
{
    return player.family == UNIT_CHARACTER && player.kind == CHAR_RYU &&
           player.record < CHARACTERS && !player.fresh &&
           (!hidden[0] || hidden[0]->matches(player));
}

Refusal body_interruption_reason()
{
    if (scene_current != SCENE_NONE || scene_pending != SCENE_NONE ||
        scene_is_playing()) {
        return Refusal::scene;
    }
    if (map_state != MAP_STATE_RUNNING || map_next != MAP_NONE ||
        followed_link.active) {
        return Refusal::map;
    }
    if (puzzle_request != PUZZLE_NONE || map_request != MAP_REQUEST_NONE ||
        play_request != PLAY_REQUEST_NONE || save_request.used ||
        player_files_pending != PLAYER_SET_NONE ||
        play_hold_level() != PLAY_HOLD_LEVEL_NONE || world_paused ||
        movie_playing < MOVIE_NONE) {
        return Refusal::request;
    }
    const auto &s = state();
    if (!player_control || !s.enabled) {
        return Refusal::control;
    }
    if (!info().health_total || s.defeat != DEFEAT_NONE ||
        player_revive_steps) {
        return Refusal::life;
    }
    if (s.hold.state != HOLD_NONE || s.hang.hung || s.blow.pending ||
        player.start_move != MOVE_NONE) {
        return Refusal::held;
    }
    return Refusal::none;
}

Refusal body_departure_refusal()
{
    if (const auto reason = body_interruption_reason();
        reason != Refusal::none) {
        return reason;
    }
    // The last step may have hit him, and his turn to react is still to come.
    if (player.move_subclass == MOVE_SUBCLASS_STRUCK ||
        info().struck_by[0].unit != UNIT_NONE) {
        return Refusal::staggered;
    }
    if (casts()) {
        return Refusal::casts;
    }
    const auto &s = state();
    if (info().solid != 1 || player.shown != 1 ||
        player.sounds_and_effects_off || s.move_restart) {
        return Refusal::state;
    }
    if (body_is_aloft()) {
        const auto fall = unit_class_first_move(&player, MOVE_CLASS_ALOFT);
        if (fall == MOVE_NONE ||
            unit_move_action(&player, fall) != ACTION_CARRY_JUMP) {
            return Refusal::way_back;
        }
    } else if (!body_stands() || s.surroundings.rest_unit != UNIT_NONE) {
        return Refusal::support;
    } else if (unit_class_first_move_allowed(&player) == MOVE_NONE) {
        return Refusal::way_back;
    }
    return solid_without_move() ? Refusal::solid : Refusal::none;
}

bool body_is_aloft()
{
    return player.move_class == MOVE_CLASS_ALOFT;
}

bool body_wall_flip()
{
    // He still faces the wall as he springs away. Both actions survive
    // body_leave, so the second search sees the same flip.
    const auto &s = state();
    return body_is_aloft() && s.action == ACTION_AIR_FACE_CONE &&
           unit_move_action(&player, s.previous_move) == ACTION_ALIGN_SURFACE;
}

bool body_stands()
{
    return player.move_class == MOVE_CLASS_GROUND && state().surroundings.found;
}

float body_fall()
{
    // An animation moves him in most of a jump, and then his speed is 0.
    return (std::min)({state().velocity.y, player.velocities[1].y, 0.F});
}

float body_climb()
{
    const float up = player.velocities[1].y;
    return body_is_aloft() && body_move_goes_on() && up > 0
               ? up * up / (2 * jump_slows)
               : 0;
}

bool body_move_goes_on()
{
    // What else he does in the air is an attack, a throw or a blow that he
    // took.
    return state().action == ACTION_CHARGE ||
           (body_is_aloft() && player.move_subclass == MOVE_SUBCLASS_DEFAULT);
}

void body_leave()
{
    if (body_move_goes_on()) {
        kept_move.emplace();
        // Without these two he has no shapes and gets no turn.
        player.move = MOVE_NONE;
        player.move_subclass = MOVE_SUBCLASS_NO_MOVE;
        set_solid(false);
        saved_game.charge_steps = charge_stands_still;
    } else {
        // Starting another move is how the game ends the one that he is in.
        const auto move_class = player.move_class;
        rest();
        unit_move_clear(0, move_class);
        auto &s = state();
        s.velocity = s.action_travel = s.smoothed_travel = {};
    }
    kept_key = 0;
    body_keep_hidden(false);
}

void body_keep_hidden(bool last)
{
    const bool already_away = hidden[0].has_value();
    bool carried[UNITS]{};
    each_carried([&](Unit &unit) {
        const auto i = size_t(&unit - units);
        carried[i] = true;
        if (!hidden[i] || !hidden[i]->matches(unit)) {
            hidden[i] =
                Hidden{Known(unit), unit.shown, unit.sounds_and_effects_off};
            // An item picked up during the step already inherited the
            // hidden player's flags in units_play_step.
            if (already_away && unit.family == UNIT_ITEM && !unit.carrier) {
                hidden[i]->shown = hidden[0]->shown;
                hidden[i]->muted = hidden[0]->muted;
            }
        }
        unit.shown = 0;
        unit.sounds_and_effects_off = 1;
    });
    for (size_t i = 1; i < UNITS; ++i) {
        if (!carried[i] && hidden[i]) {
            restore(i);
        }
    }
    if (kept_move) {
        hold_move_still();
    }
    keep_newest_press();
    // The game must find none of them. It reads the pad for the next step
    // before this runs again.
    play_pads[state().pad].queue_restart = 1;
    hide_presses(!last);
}

bool body_is_away()
{
    return player.move == MOVE_NONE;
}

bool body_keeps_move()
{
    return kept_move.has_value();
}

void body_put(const Landing &landing)
{
    const bool lands = landing.grounded && body_is_aloft();
    const bool stands =
        lands && unit_class_first_move(&player, MOVE_CLASS_GROUND) != MOVE_NONE;
    const float height =
        lands && !stands ? air_height(player.positions[0].y) : landing.at.y;
    const Vector left = player.positions[0];
    each_carried([](Unit &unit) { mark_trail_clear(int(&unit - units)); });
    for (auto &position : player.positions) {
        position.x = landing.at.x;
        position.y = height;
        position.z = landing.at.z;
    }
    const float facing[] = {landing.facing.x, 0, landing.facing.z};
    const float faced = yaw();
    matrix_yaw_toward(&player.matrices[0], facing);
    if (kept_move) {
        turn_travel(yaw() - faced);
        if (state().action == ACTION_CHARGE) {
            move_charge_sparks(left, player.positions[0]);
        }
    }
    unit_spaces_update(&player);
    auto &matrices = character_infos[player.record].matrices;
    player.matrices[1] = player.matrices[2] = player.matrices[0];
    matrices[1] = matrices[2] = matrices[0];
    unit_part_points_update(&player);
    for (int i = 0; i < UNIT_PARTS; ++i) {
        auto &history = player.point_history[i];
        history.before = history.before_last = player.points[i];
    }
    for (auto &contacts : player.contacts) {
        for (auto &point : contacts.points) {
            point.used = 0;
        }
    }
    for (auto &velocity : player.velocities) {
        velocity = {};
    }
    player.contact_travel = {};
    if (stands) {
        // Here a jump ends.
        drop_kept_move();
        unit_move_clear(0, MOVE_CLASS_GROUND);
        auto &s = state();
        s.velocity = s.action_travel = s.smoothed_travel = {};
    }
}

void body_protect()
{
    // Pressing on and on would otherwise make a full charge free of danger.
    if (state().action != ACTION_CHARGE) {
        player_invulnerable_steps_raise(protected_steps);
    }
}

unsigned short body_rest(float fall)
{
    rest();
    // It also keeps this step's input from him.
    state().move_restart = 1;
    if (body_is_aloft()) {
        // A move takes its first step from the travel of the last one.
        state().action_travel.y = fall;
    }
    return player.move;
}

void body_show()
{
    if (kept_move) {
        give_move_back();
    }
    for (size_t i = 0; i < UNITS; ++i) {
        restore(i);
    }
    each_carried([](Unit &unit) { units_cloths_reset(int(&unit - units)); });
    auto &pad = play_pads[state().pad];
    auto &queue = pad.queue;
    // One of this step takes the place of the one that was kept. The queue
    // started anew after the last step, so it has none that are older.
    const bool pressed = queue.head != queue.tail;
    keep_newest_press();
    const int key = std::exchange(kept_key, 0);
    if (!key || pressed) {
        return;
    }
    // Queue it as play_pads_queue_keys does with a press of this step. That has
    // run, and has counted the step on the open event, which begins with the
    // press here.
    auto &press = queue.events[queue.tail];
    press.key = static_cast<unsigned short>(key);
    --press.steps;
    press.stick_length = pad.stick_length;
    press.stick_angle = pad.stick_angle;
    queue.tail = (queue.tail + 1) % PAD_QUEUE_EVENTS;
    queue.events[queue.tail] = {};
    queue.events[queue.tail].steps = 1;
}

void body_lost()
{
    // The next one brings his own, but the record may be the same.
    if (kept_move) {
        let_charge_go_on(*kept_move);
        kept_move.reset();
    }
    hidden[0].reset();
    for (size_t i = 1; i < UNITS; ++i) {
        restore(i);
    }
    kept_key = 0;
    hide_presses(false);
}

void body_let_go_of_stick()
{
    auto &pad = play_pads[state().pad];
    pad.stick_length = 0;
    pad.stick_angle = 0;
    // An attack takes its direction from the stick at its press.
    auto &queue = pad.queue;
    for (int at = first_of_step(queue); at != queue.tail;
         at = (at + 1) % PAD_QUEUE_EVENTS) {
        queue.events[at].stick_length = 0;
        queue.events[at].stick_angle = 0;
    }
}

unsigned short body_restore(float fall)
{
    unsigned short given = MOVE_NONE;
    // Without a move he gets no turn, and then he would never take one that he
    // is about to start.
    if (player.move != MOVE_NONE) {
        drop_kept_move();
    } else if (!kept_move) {
        given = body_rest(fall);
    }
    // What took over did not ask for his press.
    kept_key = 0;
    hide_presses(false);
    body_show();
    return given;
}
} // namespace ngb::flash
