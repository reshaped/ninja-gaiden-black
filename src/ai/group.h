// characters with the same group id share a script. it assigns formation points
// and writes a variable each character's AI can read
#ifndef AI_GROUP_H
#define AI_GROUP_H

#include "math/vector.h"

struct RouteGraph;

#define GROUPS 128
#define GROUP_NO_ID 0xffff // unassigned
// formation, ranking and variable updates consider at most this many living
// members in unit index order
#define GROUP_MEMBERS 16
#define GROUP_STACK_DEPTH 16
#define GROUP_STACK_CALL 0xffff // stack count reserved for calls

// events can pause a group without losing its members or script position
#define GROUP_FREE 0
#define GROUP_RUNNING 1
#define GROUP_STOPPED 2

// a point with this w ends the list
#define GROUP_POINTS_END_W 1.0F

struct Formation {
    Vector points[GROUP_MEMBERS + 1]; // extra slot for the sentinel
};

struct GroupStackEntry {
    unsigned char *at; // resume here, or null
    // GROUP_STACK_CALL, remaining wait steps or remaining repetitions. 0
    // repeats indefinitely
    unsigned short count;
    char pad_6[2];
};

// all pointers are optional. points use map coordinates
struct GroupSetup {
    unsigned char **scripts; // null-terminated. start with script 0
    RouteGraph *route_graph;
    // files terminate both arrays of lists with null. built-in setups omit the
    // terminators
    Vector **formation_lists;
    Vector **facing_lists;
};

// formation and facing points share an index. each gives an offset for the
// member's DECISION_VALUE_FORMATION or DECISION_VALUE_FACE
struct Group {
    unsigned short id;
    char state; // GROUP_FREE, _RUNNING or _STOPPED
    unsigned char stepped; // set once its script has run. nothing reads it
    // player's area at the last group update, or ROUTE_NONE
    unsigned char area;
    // base points and offset spaces for formation and facing
    unsigned char formation_code;
    unsigned char formation_space;
    unsigned char facing_code;
    unsigned char facing_space; // nothing reads it
    char pad_9;
    unsigned short steps_up; // the script's steps. nothing reads it
    unsigned short steps_down; // counts down to 0. nothing sets it above 0
    char pad_e[2];
    Formation formation;
    Formation facing;
    // points available for assignment, or null
    Vector *formation_points;
    Vector *facing_points;
    Vector **formation_lists; // from GroupSetup
    Vector **facing_lists;
    RouteGraph *route_graph;
    // selected lists for point queries, or null
    Vector *formation_selected;
    Vector *facing_selected;
    unsigned char **scripts; // from GroupSetup
    unsigned char *at; // the script's next command, or null
    GroupStackEntry stack[GROUP_STACK_DEPTH];
    int depth;
    GroupSetup **file; // owning file or null
    char pad_2dc[4];
};

extern Group groups[GROUPS];
extern int group_setup_missed; // index missing from setup table

// return the group with this id, otherwise a free slot or null
Group *group_for_id(int id);
// clear and free the group. members retain the id
void group_reset(Group *group);
// update the player's area and run the script for each running group with
// members
void groups_update(void);

// restart with the selected setup. reusing the same setup resumes the script
// with its members intact. changing setups releases the members. a missing
// index sets group_setup_missed. a new id needs a free slot

void group_setup_take_builtin(int index, int id);
// the first call converts file offsets to pointers in place. call
// groups_release_file before unloading
void group_setup_take_from_file(GroupSetup **file, int id, int index);
// release all groups and memberships tied to file
void groups_release_file(GroupSetup **file);

// remove the members but keep the group
void group_members_remove(int id);
// release both the group and its members
inline void group_release(int id)
{
    Group *group = group_for_id(id);
    if (group) {
        group->state = GROUP_FREE;
        group_members_remove(id);
    }
}

// membership depends on id even when no group slot is active. a member with
// zero health_total counts as defeated

int group_member_count_all(int id);
int group_member_count(int id); // living members only
int group_member_count_defeated(int id);
// return the number of living members, or defeated members if defeated is set.
// optionally write indices and positions in unit index order. positive limit
// caps the count and both outputs
int group_members_find(unsigned short *indices, Vector *positions, int id,
                       int limit, int defeated);
// unit index of living member n, counting from 0. UNITS if absent
unsigned short group_member_nth(int id, int n);
// true if any member has set its raised flag
int group_any_raised(int id);

// add both companion kinds of CHAR_S_KOT, CHAR_TANK or CHAR_HYUDO to an
// existing group. this leaves the character's own membership unchanged
void unit_companions_join(int id, unsigned short index);
void unit_group_leave(unsigned short index);

// the following operations require an active group slot

// transform the list at index into world coordinates. a negative index or
// missing table clears the points. other indices must exist and the list must
// fit in GROUP_MEMBERS
void group_formation_transform(int id, int index);
void group_facing_transform(int id, int index);
// select a list for point queries. setup selects index 0. a negative index
// deselects the list. positive indices are unchecked
void group_formation_select(int id, int index);
void group_facing_select(int id, int index);
// write four world coordinates and return 1, or return 0 without writing if the
// point is missing
int group_formation_point(float *to, int id, int index);
int group_facing_point(float *to, int id, int index);
// space living members evenly around the point selected by code, facing inward.
// angles start at +z and increase toward +x. without living members the
// formation stays unchanged
void group_formation_circle(int code, int id, float radius);
// assign one point per living member until either runs out. use route distance
// when possible, straight-line distance otherwise. a missing facing point
// resets that member's facing to DECISION_CODE_NONE
//
// setup initializes formation_code to DECISION_VALUE_FORMATION. change it with
// group_formation_circle before assignment or the value will refer to itself
void group_formation_assign(int id);

// selection applies after filtering. unknown picks select no one
#define GROUP_PICK_ALL 0
#define GROUP_PICK_RANDOM 1 // one member
#define GROUP_PICK_NEAREST 2 // nearest to the player
#define GROUP_PICK_FARTHEST 3
// filters compare against key. NOT reverses the comparison. unknown filters
// keep everyone
#define GROUP_FILTER_NONE 0
#define GROUP_FILTER_GROUP_VARIABLE 1 // DECISION_VARIABLE_GROUP
#define GROUP_FILTER_NOT_GROUP_VARIABLE 2
#define GROUP_FILTER_KIND 3
#define GROUP_FILTER_NOT_KIND 4
// search equipment on the member and its linked units
#define GROUP_FILTER_ITEM_CLASS 5
#define GROUP_FILTER_NOT_ITEM_CLASS 6
#define GROUP_FILTER_ITEM_COMPONENT 7
#define GROUP_FILTER_NOT_ITEM_COMPONENT 8
// rank by distance to the player. other rank codes use unit index order
#define GROUP_RANK_NEAREST 2
#define GROUP_RANK_FARTHEST 3

// set DECISION_VARIABLE_GROUP and clear settled for each living member
void group_members_variable_set(int id, unsigned char value);
// apply the same change to the selected members after filtering by key
void group_members_variable_set_where(int id, int pick, unsigned char value,
                                      int key, int filter);
// write zero-based ranks to DECISION_VARIABLE_RANK. GROUP_FILTER_GROUP_VARIABLE
// limits ranking to living members matching key. other filters include all
// living members
void group_members_rank(int rank, int id, int filter, int key);

#endif
