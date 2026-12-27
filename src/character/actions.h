// Move.action selects movement, facing and hit response. variants with hex
// suffixes share handlers, but UNIT_CONDITION_ACTION and the transition
// bytecode can test each ID separately
#ifndef CHARACTER_ACTIONS_H
#define CHARACTER_ACTIONS_H

// GUARD_HELD_MORE marks actions in the extended guard list in transition_choose
//
// @hack type: using an enum changes three draw functions
#define ACTION_IDLE 0x00
#define ACTION_PLACED 0x01 // KOTEI_PLACED replaces idle with this
#define ACTION_GUARD_HELD_MORE 0x02
#define ACTION_IDLE_04 0x04
#define ACTION_FACE_POINT 0x05
#define ACTION_STEER 0x06
#define ACTION_STRAIGHT_07 0x07
// both also qualify for TRAIT_GUARD_HELD_MORE
#define ACTION_STEER_08 0x08
#define ACTION_STEER_09 0x09
#define ACTION_FOLLOW_DIRECTION 0x0a
#define ACTION_STRAIGHT_0B 0x0b
#define ACTION_TRACK_TOUCH 0x0c
#define ACTION_STRAIGHT_GUARD_HELD_MORE 0x0d
#define ACTION_SLOPE 0x0f

// pad drops still count if the strike's first item belongs to ITEM_SGUN
#define ACTION_SLOPE_SKIP_DROP_TALLY 0x10
#define ACTION_TRACK_PLAYER 0x11
#define ACTION_KEEP_AIM 0x12
#define ACTION_AIM_PLAYER_13 0x13
#define ACTION_HANG_TURN 0x14
#define ACTION_MATCH_LEDGE_HEIGHT 0x15
#define ACTION_GROUND_UP_16 0x16
#define ACTION_RULE_HEADING 0x17
#define ACTION_FACE_POINT_GUARD_HELD_MORE 0x18
#define ACTION_APPROACH_GOAL 0x19
#define ACTION_CIRCLE_GOAL 0x1a
#define ACTION_PULL_TO_GOAL 0x1b
#define ACTION_PULL_FACING_POINT 0x1c
#define ACTION_PULL_FACING_TRAVEL 0x1d
#define ACTION_TIMED_APPROACH 0x1e
#define ACTION_SNAP_TO_GOAL 0x1f

#define ACTION_GROUND_UP_20 0x20
#define ACTION_TURN_TO_PUSH 0x22
#define ACTION_FOLLOW_RULE_OR_PUSH 0x23
#define ACTION_TURN_TO_RULE_OR_PUSH 0x24
#define ACTION_AIM_TOUCH_STRAIGHT 0x25
#define ACTION_LEAN_STEER_OPEN 0x26
#define ACTION_SURFACE_STEER_27 0x27
#define ACTION_LEAN_STEER_CAMERA_BEHIND 0x28
#define ACTION_SURFACE_STEER_29 0x29
#define ACTION_FACE_POINT_OPEN 0x2a
#define ACTION_SURFACE_FACE_POINT 0x2b
#define ACTION_SURFACE_STRAIGHT 0x2c
#define ACTION_STRAIGHT_2D 0x2d
#define ACTION_LEAN_STEER 0x2e
#define ACTION_LEAN_STEER_AIM 0x2f

#define ACTION_UPRIGHT_ADVANCE 0x30
#define ACTION_SURFACE_FACE_UP 0x31
#define ACTION_LEAN_STEER_START_ON_SURFACE 0x32
#define ACTION_SURFACE_STICK_HELD 0x33
#define ACTION_TURN_KEEP_AIM 0x34
#define ACTION_SEEK_TARGET 0x35
#define ACTION_STRAIGHT_36 0x36
#define ACTION_TURN_IN_PLACE 0x37
#define ACTION_LEAN_AHEAD_38 0x38
#define ACTION_LEAN_TO_POINT 0x39
#define ACTION_SURFACE_AHEAD 0x3a
#define ACTION_SLOPE_HEADING 0x3b
#define ACTION_SLOPE_KEEP_JUMP 0x3c
#define ACTION_LEAN_AHEAD_3D 0x3d
#define ACTION_STRAIGHT_3E 0x3e
#define ACTION_STRAIGHT_3F 0x3f

#define ACTION_STRAIGHT_40 0x40
#define ACTION_TURN_WRAPPED_BY_RULE 0x41
#define ACTION_STRAIGHT_42 0x42
#define ACTION_START_AIM 0x43
#define ACTION_COUNT_DOWN_AIM 0x44
#define ACTION_SILENT_PARRY 0x45 // no damage, sound or rumble
#define ACTION_GROUND_OPEN 0x46
#define ACTION_PARRY 0x47
// both keep the full parry flash. only the first turns with the blow
#define ACTION_FULL_PARRY_TURN 0x48
#define ACTION_FULL_PARRY_NO_TURN 0x49
#define ACTION_IDLE_ON_SURFACE 0x4a
#define ACTION_SURFACE_STICK_SNAP 0x4b
#define ACTION_SURFACE_STICK 0x4c
#define ACTION_SURFACE_HEADING 0x4d
#define ACTION_IGNORE_BLOWS 0x4e
#define ACTION_FOLLOW_PUSH 0x4f

#define ACTION_STICK_ADVANCE 0x50
#define ACTION_STICK_FACE_POINT 0x51
#define ACTION_STICK_ALONG_UP_52 0x52
#define ACTION_STICK_GOAL 0x53
// the turn normally has no effect because facing clears the heading
#define ACTION_STRAIGHT_RATE_TURN 0x54
#define ACTION_AIR_STICK_THRUST 0x55
#define ACTION_PUSH_TO_OBJECT 0x56
#define ACTION_SEEK_OBJECT 0x57
// skip the previous pad drop on entry. this strike can still add to the tally
#define ACTION_SEEK_TARGET_SKIP_PRIOR_TALLY 0x58
#define ACTION_SEEK_NEAR_TARGET 0x59
#define ACTION_CARRY_TRAVEL 0x5a
#define ACTION_ADVANCE_UNLESS_IN_REACH 0x5b
#define ACTION_TURN_TO_TOUCH 0x5c
#define ACTION_AIM_TOUCH 0x5d
#define ACTION_TURN_TO_PLAYER 0x5e
#define ACTION_AIR_FACE_CONE 0x5f

// resets carried_moves and checks the angle of the wall ahead
#define ACTION_AIR_FACE_CONE_WALL_AHEAD 0x60
#define ACTION_ALIGN_SURFACE 0x61
#define ACTION_REVERSE_PROBE_63 0x63
#define ACTION_REVERSE_PROBE_64 0x64
#define ACTION_STRAIGHT_65 0x65
#define ACTION_STRAIGHT_66 0x66
// TRAIT_GUARD_HELD_MORE accepts ACTION_HIT_67, ACTION_HIT_68 and ACTION_HIT_6A
#define ACTION_HIT_67 0x67
#define ACTION_HIT_68 0x68
#define ACTION_ALIGN_OVER_STEPS 0x69
#define ACTION_HIT_6A 0x6a
#define ACTION_FATAL_HIT 0x6b
#define ACTION_HIT 0x6c
#define ACTION_AIM_PLAYER_6D 0x6d
#define ACTION_AIM_PLAYER_GUARD_HELD_MORE 0x6e
#define ACTION_HOLD_APPROACH 0x6f

#define ACTION_MATCH_PARTNER 0x70
#define ACTION_HOLD_ALIGN 0x71
#define ACTION_HOLD_HIT_OWNER 0x72 // try the hit owner first
// apply the first-person zoom to the field of view
#define ACTION_PAD_MOVE_ZOOM 0x73
#define ACTION_PAD_MOVE 0x74
#define ACTION_FIT_GROUND 0x75
#define ACTION_FIT_GROUND_SLOW 0x76
#define ACTION_INACTIVE 0x77 // cannot act or be targeted
#define ACTION_JUMP_LAUNCH 0x78
#define ACTION_JUMP_TO_POINT 0x79
#define ACTION_JUMP_TRAVEL 0x7a
#define ACTION_JUMP_FACE_UP 0x7b
#define ACTION_JUMP_FORWARD 0x7c
#define ACTION_JUMP_NORMAL 0x7d
#define ACTION_JUMP_FACE_NORMAL 0x7e
#define ACTION_ANGLED_JUMP 0x7f

// preserve carried_moves and leave slope_or_jump clear
#define ACTION_JUMP_NORMAL_KEEP_COUNT 0x80
#define ACTION_JUMP_STRAIGHT 0x81
#define ACTION_JUMP_ALONG_UP 0x82
#define ACTION_JUMP_FORWARD_UP 0x83
#define ACTION_JUMP_AHEAD 0x84
#define ACTION_JUMP_FROM_REST 0x85
#define ACTION_CARRY_JUMP 0x86
#define ACTION_TURN_TO_TRAVEL 0x87
#define ACTION_JUMP_TILTED 0x88
#define ACTION_BALLISTIC 0x89
#define ACTION_VERTICAL_JUMP 0x8a
#define ACTION_HIT_LAUNCH 0x8b
#define ACTION_HIT_LAUNCH_NO_GRAVITY 0x8c
#define ACTION_HOLD_DIRECT 0x8d
#define ACTION_RESET_CAMERA_STICK 0x8e
#define ACTION_HOLD_DIRECT_CAPPED 0x8f
// approach across the hold axis until the target is kept
#define ACTION_HOLD_ACROSS 0x91
#define ACTION_HOLD_UPRIGHT 0x92
#define ACTION_HOLD_RULE_FACING 0x93
#define ACTION_HOLD_ACROSS_CAPPED 0x94
#define ACTION_SNAP_TO_HOLD 0x95
#define ACTION_SNAP_TO_POINT 0x96
#define ACTION_EMPTY_HEALTH_97 0x97
#define ACTION_REVIVE_LINKS 0x98
#define ACTION_IDLE_99 0x99
#define ACTION_STRAIGHT_9A 0x9a
#define ACTION_SLIDE 0x9b
#define ACTION_SKIP_WALL_TEST 0x9c
// use the kept-on-rest rumble if the next move is grounded or has no class
#define ACTION_HIT_REST_RUMBLE 0x9d

#define ACTION_WALL_A0 0xa0
#define ACTION_WALL_A1 0xa1
#define ACTION_WALL_A2 0xa2
#define ACTION_IDLE_SLOW_TURN 0xa3
#define ACTION_AFLOAT_TURN 0xa4
#define ACTION_AFLOAT_SLOW_TURN_A5 0xa5
#define ACTION_AFLOAT_SLOW_TURN_A6 0xa6
#define ACTION_AFLOAT_PULL 0xa7
#define ACTION_EMPTY_HEALTH_A8 0xa8
#define ACTION_STEER_EARLY 0xaa
#define ACTION_SWIM_PULL 0xab
#define ACTION_SWIM_PULL_UPRIGHT 0xac
#define ACTION_STICK_UPRIGHT 0xad
#define ACTION_STICK_ALONG_UP_AE 0xae
#define ACTION_GOAL_TILTED 0xaf

#define ACTION_SWIM_PROPEL 0xb0
#define ACTION_RISE_OR_SINK 0xb1
#define ACTION_EMPTY_HEALTH_B2 0xb2
#define ACTION_PULL_AHEAD 0xb4
#define ACTION_SINK_TURN 0xb5
#define ACTION_SINK_SLOW_TURN 0xb6
#define ACTION_TAKE_HOLD 0xb7
// enemy Ryu can parry a hit from behind during a listed move
#define ACTION_TALLIED_PARRY_BY_MOVE 0xb8
#define ACTION_CHARGE 0xb9
#define ACTION_APPROACH_FACING_POINT 0xba
#define ACTION_SKIP_POSITION_PROBE 0xbb
#define ACTION_AIM_MOVE 0xbc
#define ACTION_DROP 0xbd
#define ACTION_ADVANCE_GUARD_INPUT 0xbe
// in BLOW_STANCE_BY_COMPONENT, this is the fallback after testing the strike
#define ACTION_TALLIED_PARRY_BY_COMPONENT 0xbf
#define ACTION_NONE 0xff

// parries block ordinary damage. a nonzero hit level can still cost health
// unless the parry is ACTION_SILENT_PARRY
//
// @hack spelling: macros instead of inline functions
#define ACTION_IS_PARRY(action)                                                \
    ((action) == ACTION_SILENT_PARRY || (action) == ACTION_PARRY ||            \
     (action) == ACTION_TALLIED_PARRY_BY_MOVE ||                               \
     (action) == ACTION_FULL_PARRY_TURN ||                                     \
     (action) == ACTION_FULL_PARRY_NO_TURN ||                                  \
     (action) == ACTION_TALLIED_PARRY_BY_COMPONENT)
// only these parries count toward reaction_tally_bonus
#define ACTION_IS_TALLIED_PARRY(action)                                        \
    ((action) == ACTION_TALLIED_PARRY_BY_MOVE ||                               \
     (action) == ACTION_TALLIED_PARRY_BY_COMPONENT)

// on the ground or at rest, these actions keep the collision column aligned
// with heading_up even past 60 degrees of tilt
//
// @hack spelling: macro instead of an inline function
#define ACTION_COLUMN_ALONG_HEADING_UP(action)                                 \
    ((action) == ACTION_SLOPE || (action) == ACTION_SLOPE_SKIP_DROP_TALLY ||   \
     (action) == ACTION_SURFACE_STEER_27 ||                                    \
     (action) == ACTION_SURFACE_STEER_29 ||                                    \
     (action) == ACTION_SURFACE_FACE_POINT ||                                  \
     (action) == ACTION_SURFACE_STRAIGHT ||                                    \
     (action) == ACTION_SURFACE_FACE_UP ||                                     \
     (action) == ACTION_SURFACE_STICK_HELD ||                                  \
     (action) == ACTION_SURFACE_AHEAD || (action) == ACTION_SLOPE_HEADING ||   \
     (action) == ACTION_AIR_FACE_CONE ||                                       \
     (action) == ACTION_AIR_FACE_CONE_WALL_AHEAD ||                            \
     (action) == ACTION_ALIGN_SURFACE ||                                       \
     (action) == ACTION_ALIGN_OVER_STEPS || (action) == ACTION_JUMP_NORMAL ||  \
     (action) == ACTION_JUMP_FACE_NORMAL ||                                    \
     (action) == ACTION_JUMP_NORMAL_KEEP_COUNT ||                              \
     (action) == ACTION_HIT_LAUNCH_NO_GRAVITY || (action) == ACTION_WALL_A0 || \
     (action) == ACTION_WALL_A1 || (action) == ACTION_WALL_A2)

#endif
