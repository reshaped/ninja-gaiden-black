#ifdef NGB_ARM64
#include "group_bindings.h"
#endif
#include "ai/decision.h"
#include "ai/group.h"
#include "ai/route.h"
#include "character/info.h"
#include "character/state.h"
#include "map/frame.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "unit/kinds.h"
#include "unit/unit.h"

void group_setup_set(int id, const GroupSetup *setup);
void group_setups_relocate(unsigned int *file);
void unit_companions_join_by_unit(int id, Unit *unit);
void group_formation_lists_set(int id, unsigned char code, unsigned char space,
                               Vector **lists);
void group_facing_lists_set(int id, unsigned char code, unsigned char space,
                            Vector **lists);

static inline bool group_setup_listed(const GroupSetup *const *list, int index)
{
    if (!list || index < 0) {
        return false;
    }
    for (; *list; list++, index--) {
        if (index == 0) {
            return true;
        }
    }
    return false;
}

static inline void group_setup_mark_missed(void)
{
    // @hack redundant: testing the flag before setting it has no effect
    if (!group_setup_missed) {
        group_setup_missed = 1;
    }
}

// remove all members of this id and restart the group. return null if there's
// neither an existing group nor a free slot
static inline Group *group_take(int id)
{
    Group *group = group_for_id(id);
    if (group) {
        group_members_remove(id);
        group_reset(group);
        group->state = GROUP_RUNNING;
        group->id = id;
    }
    return group;
}

static inline void group_scripts_set(int id, unsigned char **scripts)
{
    Group *group = group_for_id(id);
    if (group && group->state) {
        group->scripts = scripts;
        // @hack spelling: read back group->scripts instead of using scripts[0]
        if (group->scripts) {
            group->at = *group->scripts;
        } else {
            group->at = 0;
        }
    }
}

static inline void group_route_graph_set(int id, RouteGraph *graph)
{
    Group *group = group_for_id(id);
    if (group && group->state) {
        group->route_graph = graph;
    }
}

#ifndef NGB_ARM64
static inline void pointers_relocate(unsigned int *list, unsigned int base)
{
    for (; *list; list++) {
        *list += base;
    }
}

static inline void fields_relocate(unsigned int *fields, int count,
                                   unsigned int base)
{
    // @hack spelling: advance fields instead of indexing with i
    for (int i = 0; i < count; i++, fields++) {
        if (*fields) {
            *fields += base;
        }
    }
}
#endif

// @hack link: __forceinline keeps all three calls inline. plain inline leaves
// calls in the executable
static __forceinline void
kinds_group_join(unsigned short first, unsigned short second, unsigned short id)
{
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = character_in_range_signed(i);
        if (unit && (unit->kind == first || unit->kind == second)) {
            character_infos[unit->record].group = id;
        }
    }
}

// even graphs without edges need a non-null waypoint list. otherwise the route
// search rejects paths within a single area
extern Vector group_setup_01_waypoints[1];
extern Vector group_setup_02_waypoints[1];
extern Vector group_setup_03_waypoints[1];
extern Vector group_setup_04_waypoints[1];
extern Vector group_setup_05_waypoints[1];
extern Vector group_setup_06_waypoints[1];
extern Vector group_setup_14_waypoints[1];
extern Vector group_setup_15_waypoints[1];
extern Vector group_setup_16_waypoints[1];
extern Vector group_setup_17_waypoints[1];
extern Vector group_setup_18_waypoints[1];
extern Vector group_setup_19_waypoints[1];
extern Vector group_setup_20_waypoints[1];
extern Vector group_setup_21_waypoints[1];
extern Vector group_setup_22_waypoints[1];
extern Vector group_setup_23_waypoints[1];
extern Vector group_setup_24_waypoints[1];
extern Vector group_setup_25_waypoints[1];
extern Vector group_setup_26_waypoints[1];
extern Vector group_setup_27_waypoints[1];
extern Vector group_setup_28_waypoints[1];
extern Vector group_setup_29_waypoints[1];
extern Vector group_setup_30_waypoints[1];

// built-in setups

unsigned char group_setup_00_script_00[901] = {
#include "ai/group/group_setup_00_script_00.inc"
};

unsigned char *group_setup_00_scripts[2] = {group_setup_00_script_00, 0};

RouteArea group_setup_00_areas[5] = {
#include "ai/group/group_setup_00_areas.inc"
};

Vector group_setup_00_waypoints[4] = {
#include "ai/group/group_setup_00_waypoints.inc"
};

RouteEdge group_setup_00_edges[7] = {
#include "ai/group/group_setup_00_edges.inc"
};

RouteGraph group_setup_00_graph = {
    group_setup_00_areas, group_setup_00_waypoints, group_setup_00_edges};

GroupSetup group_setup_00 = {group_setup_00_scripts, &group_setup_00_graph, 0,
                             0};

RouteArea group_setup_01_areas[2] = {
#include "ai/group/group_setup_01_areas.inc"
};

RouteEdge group_setup_01_edges[1] = {
#include "ai/group/group_setup_01_edges.inc"
};

RouteGraph group_setup_01_graph = {
    group_setup_01_areas, group_setup_01_waypoints, group_setup_01_edges};

Vector group_setup_01_formation_00[2] = {
#include "ai/group/group_setup_01_formation_00.inc"
};

Vector group_setup_01_formation_01[2] = {
#include "ai/group/group_setup_01_formation_01.inc"
};

Vector group_setup_01_formation_02[2] = {
#include "ai/group/group_setup_01_formation_02.inc"
};

Vector group_setup_01_formation_03[2] = {
#include "ai/group/group_setup_01_formation_03.inc"
};

Vector *group_setup_01_formations[4] = {
    group_setup_01_formation_00, group_setup_01_formation_01,
    group_setup_01_formation_02, group_setup_01_formation_03};

Vector group_setup_01_facing_00[2] = {
#include "ai/group/group_setup_01_facing_00.inc"
};

Vector group_setup_01_facing_01[2] = {
#include "ai/group/group_setup_01_facing_01.inc"
};

Vector group_setup_01_facing_02[2] = {
#include "ai/group/group_setup_01_facing_02.inc"
};

Vector group_setup_01_facing_03[2] = {
#include "ai/group/group_setup_01_facing_03.inc"
};

Vector *group_setup_01_facings[4] = {
    group_setup_01_facing_00, group_setup_01_facing_01,
    group_setup_01_facing_02, group_setup_01_facing_03};

GroupSetup group_setup_01 = {0, &group_setup_01_graph,
                             group_setup_01_formations, group_setup_01_facings};

unsigned char group_setup_02_script_00[30] = {
#include "ai/group/group_setup_02_script_00.inc"
};

unsigned char group_setup_02_script_01[16] = {
#include "ai/group/group_setup_02_script_01.inc"
};

unsigned char group_setup_02_script_02[12] = {
#include "ai/group/group_setup_02_script_02.inc"
};

unsigned char *group_setup_02_scripts[4] = {group_setup_02_script_00,
                                            group_setup_02_script_01,
                                            group_setup_02_script_02, 0};

RouteArea group_setup_02_areas[2] = {
#include "ai/group/group_setup_02_areas.inc"
};

RouteEdge group_setup_02_edges[1] = {
#include "ai/group/group_setup_02_edges.inc"
};

RouteGraph group_setup_02_graph = {
    group_setup_02_areas, group_setup_02_waypoints, group_setup_02_edges};

Vector group_setup_02_formation_00[5] = {
#include "ai/group/group_setup_02_formation_00.inc"
};

Vector group_setup_02_formation_01[5] = {
#include "ai/group/group_setup_02_formation_01.inc"
};

Vector group_setup_02_formation_02[5] = {
#include "ai/group/group_setup_02_formation_02.inc"
};

Vector group_setup_02_formation_03[5] = {
#include "ai/group/group_setup_02_formation_03.inc"
};

Vector *group_setup_02_formations[4] = {
    group_setup_02_formation_00, group_setup_02_formation_01,
    group_setup_02_formation_02, group_setup_02_formation_03};

Vector group_setup_02_facing_00[5] = {
#include "ai/group/group_setup_02_facing_00.inc"
};

Vector group_setup_02_facing_01[5] = {
#include "ai/group/group_setup_02_facing_01.inc"
};

Vector group_setup_02_facing_02[5] = {
#include "ai/group/group_setup_02_facing_02.inc"
};

Vector group_setup_02_facing_03[5] = {
#include "ai/group/group_setup_02_facing_03.inc"
};

Vector *group_setup_02_facings[4] = {
    group_setup_02_facing_00, group_setup_02_facing_01,
    group_setup_02_facing_02, group_setup_02_facing_03};

GroupSetup group_setup_02 = {group_setup_02_scripts, &group_setup_02_graph,
                             group_setup_02_formations, group_setup_02_facings};

RouteArea group_setup_03_areas[2] = {
#include "ai/group/group_setup_03_areas.inc"
};

RouteEdge group_setup_03_edges[1] = {
#include "ai/group/group_setup_03_edges.inc"
};

RouteGraph group_setup_03_graph = {
    group_setup_03_areas, group_setup_03_waypoints, group_setup_03_edges};

Vector group_setup_03_formation_00[2] = {
#include "ai/group/group_setup_03_formation_00.inc"
};

Vector group_setup_03_formation_01[2] = {
#include "ai/group/group_setup_03_formation_01.inc"
};

Vector group_setup_03_formation_02[2] = {
#include "ai/group/group_setup_03_formation_02.inc"
};

Vector group_setup_03_formation_03[2] = {
#include "ai/group/group_setup_03_formation_03.inc"
};

Vector *group_setup_03_formations[4] = {
    group_setup_03_formation_00, group_setup_03_formation_01,
    group_setup_03_formation_02, group_setup_03_formation_03};

Vector group_setup_03_facing_00[2] = {
#include "ai/group/group_setup_03_facing_00.inc"
};

Vector group_setup_03_facing_01[2] = {
#include "ai/group/group_setup_03_facing_01.inc"
};

Vector group_setup_03_facing_02[2] = {
#include "ai/group/group_setup_03_facing_02.inc"
};

Vector group_setup_03_facing_03[2] = {
#include "ai/group/group_setup_03_facing_03.inc"
};

Vector *group_setup_03_facings[4] = {
    group_setup_03_facing_00, group_setup_03_facing_01,
    group_setup_03_facing_02, group_setup_03_facing_03};

GroupSetup group_setup_03 = {group_setup_00_scripts, &group_setup_03_graph,
                             group_setup_03_formations, group_setup_03_facings};

RouteArea group_setup_04_areas[2] = {
#include "ai/group/group_setup_04_areas.inc"
};

RouteEdge group_setup_04_edges[1] = {
#include "ai/group/group_setup_04_edges.inc"
};

RouteGraph group_setup_04_graph = {
    group_setup_04_areas, group_setup_04_waypoints, group_setup_04_edges};

GroupSetup group_setup_04 = {0, &group_setup_04_graph, 0, 0};

RouteArea group_setup_05_areas[2] = {
#include "ai/group/group_setup_05_areas.inc"
};

RouteEdge group_setup_05_edges[1] = {
#include "ai/group/group_setup_05_edges.inc"
};

RouteGraph group_setup_05_graph = {
    group_setup_05_areas, group_setup_05_waypoints, group_setup_05_edges};

GroupSetup group_setup_05 = {0, &group_setup_05_graph, 0, 0};

RouteArea group_setup_06_areas[2] = {
#include "ai/group/group_setup_06_areas.inc"
};

RouteEdge group_setup_06_edges[1] = {
#include "ai/group/group_setup_06_edges.inc"
};

RouteGraph group_setup_06_graph = {
    group_setup_06_areas, group_setup_06_waypoints, group_setup_06_edges};

GroupSetup group_setup_06 = {0, &group_setup_06_graph, 0, 0};

unsigned char group_setup_07_script_00[25] = {
#include "ai/group/group_setup_07_script_00.inc"
};

unsigned char group_setup_07_script_01[16] = {
#include "ai/group/group_setup_07_script_01.inc"
};

unsigned char group_setup_07_script_02[12] = {
#include "ai/group/group_setup_07_script_02.inc"
};

unsigned char *group_setup_07_scripts[4] = {group_setup_07_script_00,
                                            group_setup_07_script_01,
                                            group_setup_07_script_02, 0};

GroupSetup group_setup_07 = {group_setup_07_scripts, 0, 0, 0};

unsigned char group_setup_08_script_00[28] = {
#include "ai/group/group_setup_08_script_00.inc"
};

unsigned char group_setup_08_script_01[16] = {
#include "ai/group/group_setup_08_script_01.inc"
};

unsigned char group_setup_08_script_02[12] = {
#include "ai/group/group_setup_08_script_02.inc"
};

unsigned char *group_setup_08_scripts[4] = {group_setup_08_script_00,
                                            group_setup_08_script_01,
                                            group_setup_08_script_02, 0};

GroupSetup group_setup_08 = {group_setup_08_scripts, 0, 0, 0};

unsigned char group_setup_09_script_00[4] = {
#include "ai/group/group_setup_09_script_00.inc"
};

unsigned char *group_setup_09_scripts[2] = {group_setup_09_script_00, 0};

RouteArea group_setup_09_areas[2] = {
#include "ai/group/group_setup_09_areas.inc"
};

RouteGraph group_setup_09_graph = {group_setup_09_areas, 0, 0};

Vector group_setup_09_formation_00[2] = {
#include "ai/group/group_setup_09_formation_00.inc"
};

Vector *group_setup_09_formations[1] = {group_setup_09_formation_00};

GroupSetup group_setup_09 = {group_setup_09_scripts, &group_setup_09_graph,
                             group_setup_09_formations, 0};

unsigned char group_setup_10_script_00[82] = {
#include "ai/group/group_setup_10_script_00.inc"
};

unsigned char *group_setup_10_scripts[2] = {group_setup_10_script_00, 0};

GroupSetup group_setup_10 = {group_setup_10_scripts, 0, 0, 0};

unsigned char group_setup_11_script_00[40] = {
#include "ai/group/group_setup_11_script_00.inc"
};

unsigned char group_setup_11_script_01[16] = {
#include "ai/group/group_setup_11_script_01.inc"
};

unsigned char group_setup_11_script_02[12] = {
#include "ai/group/group_setup_11_script_02.inc"
};

unsigned char *group_setup_11_scripts[4] = {group_setup_11_script_00,
                                            group_setup_11_script_01,
                                            group_setup_11_script_02, 0};

GroupSetup group_setup_11 = {group_setup_11_scripts, 0, 0, 0};

RouteArea group_setup_12_areas[5] = {
#include "ai/group/group_setup_12_areas.inc"
};

Vector group_setup_12_waypoints[4] = {
#include "ai/group/group_setup_12_waypoints.inc"
};

RouteEdge group_setup_12_edges[7] = {
#include "ai/group/group_setup_12_edges.inc"
};

RouteGraph group_setup_12_graph = {
    group_setup_12_areas, group_setup_12_waypoints, group_setup_12_edges};

GroupSetup group_setup_12 = {group_setup_09_scripts, &group_setup_12_graph, 0,
                             0};

GroupSetup group_setup_13 = {group_setup_10_scripts, 0, 0, 0};

RouteArea group_setup_14_areas[2] = {
#include "ai/group/group_setup_14_areas.inc"
};

RouteEdge group_setup_14_edges[1] = {
#include "ai/group/group_setup_14_edges.inc"
};

RouteGraph group_setup_14_graph = {
    group_setup_14_areas, group_setup_14_waypoints, group_setup_14_edges};

GroupSetup group_setup_14 = {group_setup_09_scripts, &group_setup_14_graph, 0,
                             0};

unsigned char group_setup_15_script_00[483] = {
#include "ai/group/group_setup_15_script_00.inc"
};

unsigned char *group_setup_15_scripts[2] = {group_setup_15_script_00, 0};

RouteArea group_setup_15_areas[2] = {
#include "ai/group/group_setup_15_areas.inc"
};

RouteEdge group_setup_15_edges[1] = {
#include "ai/group/group_setup_15_edges.inc"
};

RouteGraph group_setup_15_graph = {
    group_setup_15_areas, group_setup_15_waypoints, group_setup_15_edges};

Vector group_setup_15_formation_00[2] = {
#include "ai/group/group_setup_15_formation_00.inc"
};

Vector group_setup_15_formation_01[2] = {
#include "ai/group/group_setup_15_formation_01.inc"
};

Vector group_setup_15_formation_02[2] = {
#include "ai/group/group_setup_15_formation_02.inc"
};

Vector group_setup_15_formation_03[2] = {
#include "ai/group/group_setup_15_formation_03.inc"
};

Vector *group_setup_15_formations[4] = {
    group_setup_15_formation_00, group_setup_15_formation_01,
    group_setup_15_formation_02, group_setup_15_formation_03};

Vector group_setup_15_facing_00[2] = {
#include "ai/group/group_setup_15_facing_00.inc"
};

Vector group_setup_15_facing_01[2] = {
#include "ai/group/group_setup_15_facing_01.inc"
};

Vector group_setup_15_facing_02[2] = {
#include "ai/group/group_setup_15_facing_02.inc"
};

Vector group_setup_15_facing_03[2] = {
#include "ai/group/group_setup_15_facing_03.inc"
};

Vector *group_setup_15_facings[4] = {
    group_setup_15_facing_00, group_setup_15_facing_01,
    group_setup_15_facing_02, group_setup_15_facing_03};

GroupSetup group_setup_15 = {group_setup_15_scripts, &group_setup_15_graph,
                             group_setup_15_formations, group_setup_15_facings};

unsigned char group_setup_16_script_00[514] = {
#include "ai/group/group_setup_16_script_00.inc"
};

unsigned char *group_setup_16_scripts[2] = {group_setup_16_script_00, 0};

RouteArea group_setup_16_areas[2] = {
#include "ai/group/group_setup_16_areas.inc"
};

RouteEdge group_setup_16_edges[1] = {
#include "ai/group/group_setup_16_edges.inc"
};

RouteGraph group_setup_16_graph = {
    group_setup_16_areas, group_setup_16_waypoints, group_setup_16_edges};

Vector group_setup_16_formation_00[13] = {
#include "ai/group/group_setup_16_formation_00.inc"
};

Vector group_setup_16_formation_01[2] = {
#include "ai/group/group_setup_16_formation_01.inc"
};

Vector group_setup_16_formation_02[2] = {
#include "ai/group/group_setup_16_formation_02.inc"
};

Vector group_setup_16_formation_03[2] = {
#include "ai/group/group_setup_16_formation_03.inc"
};

Vector *group_setup_16_formations[4] = {
    group_setup_16_formation_00, group_setup_16_formation_01,
    group_setup_16_formation_02, group_setup_16_formation_03};

Vector group_setup_16_facing_00[2] = {
#include "ai/group/group_setup_16_facing_00.inc"
};

Vector group_setup_16_facing_01[2] = {
#include "ai/group/group_setup_16_facing_01.inc"
};

Vector group_setup_16_facing_02[2] = {
#include "ai/group/group_setup_16_facing_02.inc"
};

Vector group_setup_16_facing_03[2] = {
#include "ai/group/group_setup_16_facing_03.inc"
};

Vector *group_setup_16_facings[4] = {
    group_setup_16_facing_00, group_setup_16_facing_01,
    group_setup_16_facing_02, group_setup_16_facing_03};

GroupSetup group_setup_16 = {group_setup_16_scripts, &group_setup_16_graph,
                             group_setup_16_formations, group_setup_16_facings};

unsigned char group_setup_17_script_00[233] = {
#include "ai/group/group_setup_17_script_00.inc"
};

unsigned char *group_setup_17_scripts[2] = {group_setup_17_script_00, 0};

RouteArea group_setup_17_areas[2] = {
#include "ai/group/group_setup_17_areas.inc"
};

RouteEdge group_setup_17_edges[1] = {
#include "ai/group/group_setup_17_edges.inc"
};

RouteGraph group_setup_17_graph = {
    group_setup_17_areas, group_setup_17_waypoints, group_setup_17_edges};

Vector group_setup_17_formation_00[2] = {
#include "ai/group/group_setup_17_formation_00.inc"
};

Vector group_setup_17_formation_01[2] = {
#include "ai/group/group_setup_17_formation_01.inc"
};

Vector group_setup_17_formation_02[2] = {
#include "ai/group/group_setup_17_formation_02.inc"
};

Vector group_setup_17_formation_03[2] = {
#include "ai/group/group_setup_17_formation_03.inc"
};

Vector *group_setup_17_formations[4] = {
    group_setup_17_formation_00, group_setup_17_formation_01,
    group_setup_17_formation_02, group_setup_17_formation_03};

Vector group_setup_17_facing_00[2] = {
#include "ai/group/group_setup_17_facing_00.inc"
};

Vector group_setup_17_facing_01[2] = {
#include "ai/group/group_setup_17_facing_01.inc"
};

Vector group_setup_17_facing_02[2] = {
#include "ai/group/group_setup_17_facing_02.inc"
};

Vector group_setup_17_facing_03[2] = {
#include "ai/group/group_setup_17_facing_03.inc"
};

Vector *group_setup_17_facings[4] = {
    group_setup_17_facing_00, group_setup_17_facing_01,
    group_setup_17_facing_02, group_setup_17_facing_03};

GroupSetup group_setup_17 = {group_setup_17_scripts, &group_setup_17_graph,
                             group_setup_17_formations, group_setup_17_facings};

unsigned char group_setup_18_script_00[236] = {
#include "ai/group/group_setup_18_script_00.inc"
};

unsigned char *group_setup_18_scripts[2] = {group_setup_18_script_00, 0};

RouteArea group_setup_18_areas[2] = {
#include "ai/group/group_setup_18_areas.inc"
};

RouteEdge group_setup_18_edges[1] = {
#include "ai/group/group_setup_18_edges.inc"
};

RouteGraph group_setup_18_graph = {
    group_setup_18_areas, group_setup_18_waypoints, group_setup_18_edges};

Vector group_setup_18_formation_00[13] = {
#include "ai/group/group_setup_18_formation_00.inc"
};

Vector *group_setup_18_formations[1] = {group_setup_18_formation_00};

Vector group_setup_18_facing_00[2] = {
#include "ai/group/group_setup_18_facing_00.inc"
};

Vector group_setup_18_facing_01[2] = {
#include "ai/group/group_setup_18_facing_01.inc"
};

Vector group_setup_18_facing_02[2] = {
#include "ai/group/group_setup_18_facing_02.inc"
};

Vector group_setup_18_facing_03[2] = {
#include "ai/group/group_setup_18_facing_03.inc"
};

Vector *group_setup_18_facings[4] = {
    group_setup_18_facing_00, group_setup_18_facing_01,
    group_setup_18_facing_02, group_setup_18_facing_03};

GroupSetup group_setup_18 = {group_setup_18_scripts, &group_setup_18_graph,
                             group_setup_18_formations, group_setup_18_facings};

unsigned char group_setup_19_script_00[87] = {
#include "ai/group/group_setup_19_script_00.inc"
};

unsigned char *group_setup_19_scripts[2] = {group_setup_19_script_00, 0};

RouteArea group_setup_19_areas[2] = {
#include "ai/group/group_setup_19_areas.inc"
};

RouteEdge group_setup_19_edges[1] = {
#include "ai/group/group_setup_19_edges.inc"
};

RouteGraph group_setup_19_graph = {
    group_setup_19_areas, group_setup_19_waypoints, group_setup_19_edges};

Vector group_setup_19_formation_00[2] = {
#include "ai/group/group_setup_19_formation_00.inc"
};

Vector group_setup_19_formation_01[2] = {
#include "ai/group/group_setup_19_formation_01.inc"
};

Vector group_setup_19_formation_02[2] = {
#include "ai/group/group_setup_19_formation_02.inc"
};

Vector group_setup_19_formation_03[2] = {
#include "ai/group/group_setup_19_formation_03.inc"
};

Vector *group_setup_19_formations[4] = {
    group_setup_19_formation_00, group_setup_19_formation_01,
    group_setup_19_formation_02, group_setup_19_formation_03};

Vector group_setup_19_facing_00[2] = {
#include "ai/group/group_setup_19_facing_00.inc"
};

Vector group_setup_19_facing_01[2] = {
#include "ai/group/group_setup_19_facing_01.inc"
};

Vector group_setup_19_facing_02[2] = {
#include "ai/group/group_setup_19_facing_02.inc"
};

Vector group_setup_19_facing_03[2] = {
#include "ai/group/group_setup_19_facing_03.inc"
};

Vector *group_setup_19_facings[4] = {
    group_setup_19_facing_00, group_setup_19_facing_01,
    group_setup_19_facing_02, group_setup_19_facing_03};

GroupSetup group_setup_19 = {group_setup_19_scripts, &group_setup_19_graph,
                             group_setup_19_formations, group_setup_19_facings};

unsigned char group_setup_20_script_00[71] = {
#include "ai/group/group_setup_20_script_00.inc"
};

unsigned char *group_setup_20_scripts[2] = {group_setup_20_script_00, 0};

RouteArea group_setup_20_areas[2] = {
#include "ai/group/group_setup_20_areas.inc"
};

RouteEdge group_setup_20_edges[1] = {
#include "ai/group/group_setup_20_edges.inc"
};

RouteGraph group_setup_20_graph = {
    group_setup_20_areas, group_setup_20_waypoints, group_setup_20_edges};

Vector group_setup_20_formation_00[2] = {
#include "ai/group/group_setup_20_formation_00.inc"
};

Vector group_setup_20_formation_01[2] = {
#include "ai/group/group_setup_20_formation_01.inc"
};

Vector group_setup_20_formation_02[2] = {
#include "ai/group/group_setup_20_formation_02.inc"
};

Vector group_setup_20_formation_03[2] = {
#include "ai/group/group_setup_20_formation_03.inc"
};

Vector *group_setup_20_formations[4] = {
    group_setup_20_formation_00, group_setup_20_formation_01,
    group_setup_20_formation_02, group_setup_20_formation_03};

Vector group_setup_20_facing_00[2] = {
#include "ai/group/group_setup_20_facing_00.inc"
};

Vector group_setup_20_facing_01[2] = {
#include "ai/group/group_setup_20_facing_01.inc"
};

Vector group_setup_20_facing_02[2] = {
#include "ai/group/group_setup_20_facing_02.inc"
};

Vector group_setup_20_facing_03[2] = {
#include "ai/group/group_setup_20_facing_03.inc"
};

Vector *group_setup_20_facings[4] = {
    group_setup_20_facing_00, group_setup_20_facing_01,
    group_setup_20_facing_02, group_setup_20_facing_03};

GroupSetup group_setup_20 = {group_setup_20_scripts, &group_setup_20_graph,
                             group_setup_20_formations, group_setup_20_facings};

unsigned char group_setup_21_script_00[7] = {
#include "ai/group/group_setup_21_script_00.inc"
};

unsigned char *group_setup_21_scripts[2] = {group_setup_21_script_00, 0};

RouteArea group_setup_21_areas[2] = {
#include "ai/group/group_setup_21_areas.inc"
};

RouteEdge group_setup_21_edges[1] = {
#include "ai/group/group_setup_21_edges.inc"
};

RouteGraph group_setup_21_graph = {
    group_setup_21_areas, group_setup_21_waypoints, group_setup_21_edges};

Vector group_setup_21_formation_00[2] = {
#include "ai/group/group_setup_21_formation_00.inc"
};

Vector group_setup_21_formation_01[2] = {
#include "ai/group/group_setup_21_formation_01.inc"
};

Vector group_setup_21_formation_02[2] = {
#include "ai/group/group_setup_21_formation_02.inc"
};

Vector group_setup_21_formation_03[2] = {
#include "ai/group/group_setup_21_formation_03.inc"
};

Vector *group_setup_21_formations[4] = {
    group_setup_21_formation_00, group_setup_21_formation_01,
    group_setup_21_formation_02, group_setup_21_formation_03};

Vector group_setup_21_facing_00[2] = {
#include "ai/group/group_setup_21_facing_00.inc"
};

Vector group_setup_21_facing_01[2] = {
#include "ai/group/group_setup_21_facing_01.inc"
};

Vector group_setup_21_facing_02[2] = {
#include "ai/group/group_setup_21_facing_02.inc"
};

Vector group_setup_21_facing_03[2] = {
#include "ai/group/group_setup_21_facing_03.inc"
};

Vector *group_setup_21_facings[4] = {
    group_setup_21_facing_00, group_setup_21_facing_01,
    group_setup_21_facing_02, group_setup_21_facing_03};

GroupSetup group_setup_21 = {group_setup_21_scripts, &group_setup_21_graph,
                             group_setup_21_formations, group_setup_21_facings};

unsigned char group_setup_22_script_00[321] = {
#include "ai/group/group_setup_22_script_00.inc"
};

unsigned char *group_setup_22_scripts[2] = {group_setup_22_script_00, 0};

RouteArea group_setup_22_areas[2] = {
#include "ai/group/group_setup_22_areas.inc"
};

RouteEdge group_setup_22_edges[1] = {
#include "ai/group/group_setup_22_edges.inc"
};

RouteGraph group_setup_22_graph = {
    group_setup_22_areas, group_setup_22_waypoints, group_setup_22_edges};

Vector group_setup_22_formation_00[2] = {
#include "ai/group/group_setup_22_formation_00.inc"
};

Vector group_setup_22_formation_01[2] = {
#include "ai/group/group_setup_22_formation_01.inc"
};

Vector group_setup_22_formation_02[2] = {
#include "ai/group/group_setup_22_formation_02.inc"
};

Vector group_setup_22_formation_03[2] = {
#include "ai/group/group_setup_22_formation_03.inc"
};

Vector *group_setup_22_formations[4] = {
    group_setup_22_formation_00, group_setup_22_formation_01,
    group_setup_22_formation_02, group_setup_22_formation_03};

Vector group_setup_22_facing_00[2] = {
#include "ai/group/group_setup_22_facing_00.inc"
};

Vector group_setup_22_facing_01[2] = {
#include "ai/group/group_setup_22_facing_01.inc"
};

Vector group_setup_22_facing_02[2] = {
#include "ai/group/group_setup_22_facing_02.inc"
};

Vector group_setup_22_facing_03[2] = {
#include "ai/group/group_setup_22_facing_03.inc"
};

Vector *group_setup_22_facings[4] = {
    group_setup_22_facing_00, group_setup_22_facing_01,
    group_setup_22_facing_02, group_setup_22_facing_03};

GroupSetup group_setup_22 = {group_setup_22_scripts, &group_setup_22_graph,
                             group_setup_22_formations, group_setup_22_facings};

unsigned char group_setup_23_script_00[114] = {
#include "ai/group/group_setup_23_script_00.inc"
};

unsigned char *group_setup_23_scripts[2] = {group_setup_23_script_00, 0};

RouteArea group_setup_23_areas[2] = {
#include "ai/group/group_setup_23_areas.inc"
};

RouteEdge group_setup_23_edges[1] = {
#include "ai/group/group_setup_23_edges.inc"
};

RouteGraph group_setup_23_graph = {
    group_setup_23_areas, group_setup_23_waypoints, group_setup_23_edges};

Vector group_setup_23_formation_00[2] = {
#include "ai/group/group_setup_23_formation_00.inc"
};

Vector group_setup_23_formation_01[2] = {
#include "ai/group/group_setup_23_formation_01.inc"
};

Vector group_setup_23_formation_02[2] = {
#include "ai/group/group_setup_23_formation_02.inc"
};

Vector group_setup_23_formation_03[2] = {
#include "ai/group/group_setup_23_formation_03.inc"
};

Vector *group_setup_23_formations[4] = {
    group_setup_23_formation_00, group_setup_23_formation_01,
    group_setup_23_formation_02, group_setup_23_formation_03};

Vector group_setup_23_facing_00[2] = {
#include "ai/group/group_setup_23_facing_00.inc"
};

Vector group_setup_23_facing_01[2] = {
#include "ai/group/group_setup_23_facing_01.inc"
};

Vector group_setup_23_facing_02[2] = {
#include "ai/group/group_setup_23_facing_02.inc"
};

Vector group_setup_23_facing_03[2] = {
#include "ai/group/group_setup_23_facing_03.inc"
};

Vector *group_setup_23_facings[4] = {
    group_setup_23_facing_00, group_setup_23_facing_01,
    group_setup_23_facing_02, group_setup_23_facing_03};

GroupSetup group_setup_23 = {group_setup_23_scripts, &group_setup_23_graph,
                             group_setup_23_formations, group_setup_23_facings};

unsigned char group_setup_24_script_00[106] = {
#include "ai/group/group_setup_24_script_00.inc"
};

unsigned char *group_setup_24_scripts[2] = {group_setup_24_script_00, 0};

RouteArea group_setup_24_areas[2] = {
#include "ai/group/group_setup_24_areas.inc"
};

RouteEdge group_setup_24_edges[1] = {
#include "ai/group/group_setup_24_edges.inc"
};

RouteGraph group_setup_24_graph = {
    group_setup_24_areas, group_setup_24_waypoints, group_setup_24_edges};

Vector group_setup_24_formation_00[13] = {
#include "ai/group/group_setup_24_formation_00.inc"
};

Vector group_setup_24_formation_01[2] = {
#include "ai/group/group_setup_24_formation_01.inc"
};

Vector group_setup_24_formation_02[2] = {
#include "ai/group/group_setup_24_formation_02.inc"
};

Vector group_setup_24_formation_03[2] = {
#include "ai/group/group_setup_24_formation_03.inc"
};

Vector *group_setup_24_formations[4] = {
    group_setup_24_formation_00, group_setup_24_formation_01,
    group_setup_24_formation_02, group_setup_24_formation_03};

Vector group_setup_24_facing_00[2] = {
#include "ai/group/group_setup_24_facing_00.inc"
};

Vector group_setup_24_facing_01[2] = {
#include "ai/group/group_setup_24_facing_01.inc"
};

Vector group_setup_24_facing_02[2] = {
#include "ai/group/group_setup_24_facing_02.inc"
};

Vector group_setup_24_facing_03[2] = {
#include "ai/group/group_setup_24_facing_03.inc"
};

Vector *group_setup_24_facings[4] = {
    group_setup_24_facing_00, group_setup_24_facing_01,
    group_setup_24_facing_02, group_setup_24_facing_03};

GroupSetup group_setup_24 = {group_setup_24_scripts, &group_setup_24_graph,
                             group_setup_24_formations, group_setup_24_facings};

unsigned char group_setup_25_script_00[75] = {
#include "ai/group/group_setup_25_script_00.inc"
};

unsigned char *group_setup_25_scripts[2] = {group_setup_25_script_00, 0};

RouteArea group_setup_25_areas[2] = {
#include "ai/group/group_setup_25_areas.inc"
};

RouteEdge group_setup_25_edges[1] = {
#include "ai/group/group_setup_25_edges.inc"
};

RouteGraph group_setup_25_graph = {
    group_setup_25_areas, group_setup_25_waypoints, group_setup_25_edges};

Vector group_setup_25_formation_00[2] = {
#include "ai/group/group_setup_25_formation_00.inc"
};

Vector group_setup_25_formation_01[2] = {
#include "ai/group/group_setup_25_formation_01.inc"
};

Vector group_setup_25_formation_02[2] = {
#include "ai/group/group_setup_25_formation_02.inc"
};

Vector group_setup_25_formation_03[2] = {
#include "ai/group/group_setup_25_formation_03.inc"
};

Vector *group_setup_25_formations[4] = {
    group_setup_25_formation_00, group_setup_25_formation_01,
    group_setup_25_formation_02, group_setup_25_formation_03};

Vector group_setup_25_facing_00[2] = {
#include "ai/group/group_setup_25_facing_00.inc"
};

Vector group_setup_25_facing_01[2] = {
#include "ai/group/group_setup_25_facing_01.inc"
};

Vector group_setup_25_facing_02[2] = {
#include "ai/group/group_setup_25_facing_02.inc"
};

Vector group_setup_25_facing_03[2] = {
#include "ai/group/group_setup_25_facing_03.inc"
};

Vector *group_setup_25_facings[4] = {
    group_setup_25_facing_00, group_setup_25_facing_01,
    group_setup_25_facing_02, group_setup_25_facing_03};

GroupSetup group_setup_25 = {group_setup_25_scripts, &group_setup_25_graph,
                             group_setup_25_formations, group_setup_25_facings};

unsigned char group_setup_26_script_00[61] = {
#include "ai/group/group_setup_26_script_00.inc"
};

unsigned char *group_setup_26_scripts[2] = {group_setup_26_script_00, 0};

RouteArea group_setup_26_areas[2] = {
#include "ai/group/group_setup_26_areas.inc"
};

RouteEdge group_setup_26_edges[1] = {
#include "ai/group/group_setup_26_edges.inc"
};

RouteGraph group_setup_26_graph = {
    group_setup_26_areas, group_setup_26_waypoints, group_setup_26_edges};

Vector group_setup_26_formation_00[13] = {
#include "ai/group/group_setup_26_formation_00.inc"
};

Vector group_setup_26_formation_01[2] = {
#include "ai/group/group_setup_26_formation_01.inc"
};

Vector group_setup_26_formation_02[2] = {
#include "ai/group/group_setup_26_formation_02.inc"
};

Vector group_setup_26_formation_03[2] = {
#include "ai/group/group_setup_26_formation_03.inc"
};

Vector *group_setup_26_formations[4] = {
    group_setup_26_formation_00, group_setup_26_formation_01,
    group_setup_26_formation_02, group_setup_26_formation_03};

Vector group_setup_26_facing_00[2] = {
#include "ai/group/group_setup_26_facing_00.inc"
};

Vector group_setup_26_facing_01[2] = {
#include "ai/group/group_setup_26_facing_01.inc"
};

Vector group_setup_26_facing_02[2] = {
#include "ai/group/group_setup_26_facing_02.inc"
};

Vector group_setup_26_facing_03[2] = {
#include "ai/group/group_setup_26_facing_03.inc"
};

Vector *group_setup_26_facings[4] = {
    group_setup_26_facing_00, group_setup_26_facing_01,
    group_setup_26_facing_02, group_setup_26_facing_03};

GroupSetup group_setup_26 = {group_setup_26_scripts, &group_setup_26_graph,
                             group_setup_26_formations, group_setup_26_facings};

unsigned char group_setup_27_script_00[265] = {
#include "ai/group/group_setup_27_script_00.inc"
};

unsigned char *group_setup_27_scripts[2] = {group_setup_27_script_00, 0};

RouteArea group_setup_27_areas[2] = {
#include "ai/group/group_setup_27_areas.inc"
};

RouteEdge group_setup_27_edges[1] = {
#include "ai/group/group_setup_27_edges.inc"
};

RouteGraph group_setup_27_graph = {
    group_setup_27_areas, group_setup_27_waypoints, group_setup_27_edges};

Vector group_setup_27_formation_00[2] = {
#include "ai/group/group_setup_27_formation_00.inc"
};

Vector group_setup_27_formation_01[2] = {
#include "ai/group/group_setup_27_formation_01.inc"
};

Vector group_setup_27_formation_02[2] = {
#include "ai/group/group_setup_27_formation_02.inc"
};

Vector group_setup_27_formation_03[2] = {
#include "ai/group/group_setup_27_formation_03.inc"
};

Vector *group_setup_27_formations[4] = {
    group_setup_27_formation_00, group_setup_27_formation_01,
    group_setup_27_formation_02, group_setup_27_formation_03};

Vector group_setup_27_facing_00[2] = {
#include "ai/group/group_setup_27_facing_00.inc"
};

Vector group_setup_27_facing_01[2] = {
#include "ai/group/group_setup_27_facing_01.inc"
};

Vector group_setup_27_facing_02[2] = {
#include "ai/group/group_setup_27_facing_02.inc"
};

Vector group_setup_27_facing_03[2] = {
#include "ai/group/group_setup_27_facing_03.inc"
};

Vector *group_setup_27_facings[4] = {
    group_setup_27_facing_00, group_setup_27_facing_01,
    group_setup_27_facing_02, group_setup_27_facing_03};

GroupSetup group_setup_27 = {group_setup_27_scripts, &group_setup_27_graph,
                             group_setup_27_formations, group_setup_27_facings};

unsigned char group_setup_28_script_00[33] = {
#include "ai/group/group_setup_28_script_00.inc"
};

unsigned char *group_setup_28_scripts[2] = {group_setup_28_script_00, 0};

RouteArea group_setup_28_areas[2] = {
#include "ai/group/group_setup_28_areas.inc"
};

RouteEdge group_setup_28_edges[1] = {
#include "ai/group/group_setup_28_edges.inc"
};

RouteGraph group_setup_28_graph = {
    group_setup_28_areas, group_setup_28_waypoints, group_setup_28_edges};

Vector group_setup_28_formation_00[2] = {
#include "ai/group/group_setup_28_formation_00.inc"
};

Vector group_setup_28_formation_01[2] = {
#include "ai/group/group_setup_28_formation_01.inc"
};

Vector group_setup_28_formation_02[2] = {
#include "ai/group/group_setup_28_formation_02.inc"
};

Vector group_setup_28_formation_03[2] = {
#include "ai/group/group_setup_28_formation_03.inc"
};

Vector *group_setup_28_formations[4] = {
    group_setup_28_formation_00, group_setup_28_formation_01,
    group_setup_28_formation_02, group_setup_28_formation_03};

Vector group_setup_28_facing_00[2] = {
#include "ai/group/group_setup_28_facing_00.inc"
};

Vector group_setup_28_facing_01[2] = {
#include "ai/group/group_setup_28_facing_01.inc"
};

Vector group_setup_28_facing_02[2] = {
#include "ai/group/group_setup_28_facing_02.inc"
};

Vector group_setup_28_facing_03[2] = {
#include "ai/group/group_setup_28_facing_03.inc"
};

Vector *group_setup_28_facings[4] = {
    group_setup_28_facing_00, group_setup_28_facing_01,
    group_setup_28_facing_02, group_setup_28_facing_03};

GroupSetup group_setup_28 = {group_setup_28_scripts, &group_setup_28_graph,
                             group_setup_28_formations, group_setup_28_facings};

unsigned char group_setup_29_script_00[103] = {
#include "ai/group/group_setup_29_script_00.inc"
};

unsigned char *group_setup_29_scripts[2] = {group_setup_29_script_00, 0};

RouteArea group_setup_29_areas[2] = {
#include "ai/group/group_setup_29_areas.inc"
};

RouteEdge group_setup_29_edges[1] = {
#include "ai/group/group_setup_29_edges.inc"
};

RouteGraph group_setup_29_graph = {
    group_setup_29_areas, group_setup_29_waypoints, group_setup_29_edges};

Vector group_setup_29_formation_00[13] = {
#include "ai/group/group_setup_29_formation_00.inc"
};

Vector group_setup_29_formation_01[2] = {
#include "ai/group/group_setup_29_formation_01.inc"
};

Vector group_setup_29_formation_02[2] = {
#include "ai/group/group_setup_29_formation_02.inc"
};

Vector group_setup_29_formation_03[2] = {
#include "ai/group/group_setup_29_formation_03.inc"
};

Vector *group_setup_29_formations[4] = {
    group_setup_29_formation_00, group_setup_29_formation_01,
    group_setup_29_formation_02, group_setup_29_formation_03};

Vector group_setup_29_facing_00[2] = {
#include "ai/group/group_setup_29_facing_00.inc"
};

Vector group_setup_29_facing_01[2] = {
#include "ai/group/group_setup_29_facing_01.inc"
};

Vector group_setup_29_facing_02[2] = {
#include "ai/group/group_setup_29_facing_02.inc"
};

Vector group_setup_29_facing_03[2] = {
#include "ai/group/group_setup_29_facing_03.inc"
};

Vector *group_setup_29_facings[4] = {
    group_setup_29_facing_00, group_setup_29_facing_01,
    group_setup_29_facing_02, group_setup_29_facing_03};

GroupSetup group_setup_29 = {group_setup_29_scripts, &group_setup_29_graph,
                             group_setup_29_formations, group_setup_29_facings};

unsigned char group_setup_30_script_00[58] = {
#include "ai/group/group_setup_30_script_00.inc"
};

unsigned char *group_setup_30_scripts[2] = {group_setup_30_script_00, 0};

RouteArea group_setup_30_areas[2] = {
#include "ai/group/group_setup_30_areas.inc"
};

RouteEdge group_setup_30_edges[1] = {
#include "ai/group/group_setup_30_edges.inc"
};

RouteGraph group_setup_30_graph = {
    group_setup_30_areas, group_setup_30_waypoints, group_setup_30_edges};

Vector group_setup_30_formation_00[13] = {
#include "ai/group/group_setup_30_formation_00.inc"
};

Vector group_setup_30_formation_01[2] = {
#include "ai/group/group_setup_30_formation_01.inc"
};

Vector group_setup_30_formation_02[2] = {
#include "ai/group/group_setup_30_formation_02.inc"
};

Vector group_setup_30_formation_03[2] = {
#include "ai/group/group_setup_30_formation_03.inc"
};

Vector *group_setup_30_formations[4] = {
    group_setup_30_formation_00, group_setup_30_formation_01,
    group_setup_30_formation_02, group_setup_30_formation_03};

Vector group_setup_30_facing_00[2] = {
#include "ai/group/group_setup_30_facing_00.inc"
};

Vector group_setup_30_facing_01[2] = {
#include "ai/group/group_setup_30_facing_01.inc"
};

Vector group_setup_30_facing_02[2] = {
#include "ai/group/group_setup_30_facing_02.inc"
};

Vector group_setup_30_facing_03[2] = {
#include "ai/group/group_setup_30_facing_03.inc"
};

Vector *group_setup_30_facings[4] = {
    group_setup_30_facing_00, group_setup_30_facing_01,
    group_setup_30_facing_02, group_setup_30_facing_03};

GroupSetup group_setup_30 = {group_setup_30_scripts, &group_setup_30_graph,
                             group_setup_30_formations, group_setup_30_facings};

const GroupSetup *group_setups[] = {
    &group_setup_00, &group_setup_01, &group_setup_02, &group_setup_03,
    &group_setup_04, &group_setup_05, &group_setup_06, &group_setup_07,
    &group_setup_08, &group_setup_09, &group_setup_10, &group_setup_11,
    &group_setup_12, &group_setup_13, &group_setup_14, &group_setup_15,
    &group_setup_16, &group_setup_17, &group_setup_18, &group_setup_19,
    &group_setup_20, &group_setup_21, &group_setup_22, &group_setup_23,
    &group_setup_24, &group_setup_25, &group_setup_26, &group_setup_27,
    &group_setup_28, &group_setup_29, &group_setup_30, 0};

int group_setup_missed;

Vector group_setup_01_waypoints[1] = {0};

Vector group_setup_02_waypoints[1] = {0};

Vector group_setup_03_waypoints[1] = {0};

Vector group_setup_04_waypoints[1] = {0};

Vector group_setup_05_waypoints[1] = {0};

Vector group_setup_06_waypoints[1] = {0};

Vector group_setup_14_waypoints[1] = {0};

Vector group_setup_15_waypoints[1] = {0};

Vector group_setup_16_waypoints[1] = {0};

Vector group_setup_17_waypoints[1] = {0};

Vector group_setup_18_waypoints[1] = {0};

Vector group_setup_19_waypoints[1] = {0};

Vector group_setup_20_waypoints[1] = {0};

Vector group_setup_21_waypoints[1] = {0};

Vector group_setup_22_waypoints[1] = {0};

Vector group_setup_23_waypoints[1] = {0};

Vector group_setup_24_waypoints[1] = {0};

Vector group_setup_25_waypoints[1] = {0};

Vector group_setup_26_waypoints[1] = {0};

Vector group_setup_27_waypoints[1] = {0};

Vector group_setup_28_waypoints[1] = {0};

Vector group_setup_29_waypoints[1] = {0};

Vector group_setup_30_waypoints[1] = {0};

Group *group_for_id(int id)
{
    Group *found = 0;
    for (int i = 0; i < GROUPS; i++) {
        Group *group = &groups[i];
        if (group->state && id == group->id) {
            found = group;
            break;
        }
    }
    if (!found) {
        for (int i = 0; i < GROUPS; i++) {
            Group *group = &groups[i];
            if (!group->state) {
                found = group;
                break;
            }
        }
    }
    return found;
}

void group_setup_take(int id, const GroupSetup *setup)
{
    Group *group = group_for_id(id);
    if (!group) {
        return;
    }
    if (group->state && group->scripts == setup->scripts &&
        group->route_graph == setup->route_graph &&
        group->formation_lists == setup->formation_lists &&
        group->facing_lists == setup->facing_lists) {
        // resume without resetting script position
        group->state = GROUP_RUNNING;
        return;
    }
    // @hack redundant: group_take looks up the same group again
    if (group_take(id)) {
        group_setup_set(id, setup);
    }
}

void group_setup_set(int id, const GroupSetup *setup)
{
    // @hack redundant: all four setters look up the group separately
    group_scripts_set(id, setup->scripts);
    group_route_graph_set(id, setup->route_graph);
    group_formation_lists_set(id, DECISION_VALUE_FORMATION, DECISION_SPACE_BASE,
                              setup->formation_lists);
    group_facing_lists_set(id, DECISION_CODE_SELF, DECISION_SPACE_BASE,
                           setup->facing_lists);
}

void group_setup_take_builtin(int index, int id)
{
    if (!group_setup_listed(group_setups, index)) {
        group_setup_mark_missed();
        return;
    }
    group_setup_take(id, group_setups[index]);
}

void group_setup_take_from_file(GroupSetup **file, int id, int index)
{
#ifdef NGB_ARM64
    GroupSetup **directory = file ? ngb::group_setups(file) : 0;
#else
    GroupSetup **directory = file;
#endif
    if (!group_setup_listed(directory, index)) {
        group_setup_mark_missed();
        return;
    }
#ifndef NGB_ARM64
    group_setups_relocate((unsigned int *)file);
#endif
    group_setup_take(id, directory[index]);
    Group *group = group_for_id(id);
    if (group) {
        group->file = file;
    }
}

void groups_release_file(GroupSetup **file)
{
    for (int i = 0; i < GROUPS; i++) {
        if (groups[i].state && file == groups[i].file) {
            group_release(groups[i].id);
        }
    }
}

#ifndef NGB_ARM64
// convert file offsets to pointers once. setups may share script lists. sharing
// a graph, a setup or an array of point lists adds the base address twice
void group_setups_relocate(unsigned int *file)
{
    unsigned int base = (unsigned int)file;
    unsigned int **setups = (unsigned int **)file;
    // unrelocated offsets are smaller than the base address
    if (!file || base <= *file) {
        return;
    }
    pointers_relocate(file, base);
    for (; *setups; setups++) {
        unsigned int *words = *setups;
        fields_relocate(words, sizeof(GroupSetup) / sizeof(unsigned int), base);
        const GroupSetup *setup = (const GroupSetup *)words;
        // a shared script list may already contain pointers
        unsigned int *scripts = (unsigned int *)setup->scripts;
        if (scripts) {
            for (; *scripts; scripts++) {
                if (base > *scripts) {
                    *scripts += base;
                }
            }
        }
        unsigned int *graph = (unsigned int *)setup->route_graph;
        if (graph) {
            fields_relocate(graph, sizeof(RouteGraph) / sizeof(unsigned int),
                            base);
        }
        unsigned int *formation_lists = (unsigned int *)setup->formation_lists;
        if (formation_lists) {
            pointers_relocate(formation_lists, base);
        }
        unsigned int *facing_lists = (unsigned int *)setup->facing_lists;
        if (facing_lists) {
            pointers_relocate(facing_lists, base);
        }
    }
}
#endif

void unit_companions_join(int id, unsigned short index)
{
    Unit *unit = character_in_range(index);
    if (unit) {
        unit_companions_join_by_unit(id, unit);
    }
}

void unit_companions_join_by_unit(int id, Unit *unit)
{
    Group *group = group_for_id(id);
    if (!group || !group->state) {
        return;
    }
    if (unit->kind == CHAR_S_KOT) {
        kinds_group_join(CHAR_S_KOH, CHAR_BON_A, id);
    }
    if (unit->kind == CHAR_TANK) {
        kinds_group_join(CHAR_TAN_H, CHAR_TAN_K, id);
    }
    if (unit->kind == CHAR_HYUDO) {
        kinds_group_join(CHAR_HYU_R, CHAR_HYU_L, id);
    }
}

void unit_group_leave(unsigned short index)
{
    Unit *unit = character_in_range(index);
    if (unit) {
        character_infos[unit->record].group = GROUP_NO_ID;
    }
}

void group_formation_lists_set(int id, unsigned char code, unsigned char space,
                               Vector **lists)
{
    Group *group = group_for_id(id);
    if (!group || !group->state) {
        return;
    }
    group->formation_code = code;
    group->formation_space = space;
    group->formation_lists = lists;
    group_formation_select(id, 0);
}

void group_facing_lists_set(int id, unsigned char code, unsigned char space,
                            Vector **lists)
{
    Group *group = group_for_id(id);
    if (!group || !group->state) {
        return;
    }
    group->facing_code = code;
    group->facing_space = space;
    group->facing_lists = lists;
    group_facing_select(id, 0);
}

void group_formation_transform(int id, int index)
{
    Group *group = group_for_id(id);
    if (!group || !group->state) {
        return;
    }
    if (index < 0 || !group->formation_lists) {
        group->formation_points = 0;
        return;
    }
    Vector *to = group->formation.points;
    Vector *from = group->formation_lists[index];
    matrix_push(&map_frames[map_frame_current].to_world);
    for (; GROUP_POINTS_END_W != from->w; to++, from++) {
        matrix_current_transform_point(&to->x, &from->x);
        // transforming a point sets w to 1, the list terminator
        to->w = 0.0F;
    }
    matrix_pop(1);
    vector_set(to, 0.0F, 0.0F, 0.0F, GROUP_POINTS_END_W);
    group->formation_points = group->formation.points;
}

void group_facing_transform(int id, int index)
{
    Group *group = group_for_id(id);
    if (!group || !group->state) {
        return;
    }
    if (index < 0 || !group->facing_lists) {
        group->facing_points = 0;
        return;
    }
    Vector *to = group->facing.points;
    Vector *from = group->facing_lists[index];
    matrix_push(&map_frames[map_frame_current].to_world);
    for (; GROUP_POINTS_END_W != from->w; to++, from++) {
        matrix_current_transform_point(&to->x, &from->x);
        to->w = 0.0F;
    }
    matrix_pop(1);
    vector_set(to, 0.0F, 0.0F, 0.0F, GROUP_POINTS_END_W);
    group->facing_points = group->facing.points;
}

void group_formation_select(int id, int index)
{
    Group *group = group_for_id(id);
    if (!group || !group->state) {
        return;
    }
    if (index >= 0 && group->formation_lists) {
        group->formation_selected = group->formation_lists[index];
    } else {
        group->formation_selected = 0;
    }
}

void group_facing_select(int id, int index)
{
    Group *group = group_for_id(id);
    if (!group || !group->state) {
        return;
    }
    if (index >= 0 && group->facing_lists) {
        group->facing_selected = group->facing_lists[index];
    } else {
        group->facing_selected = 0;
    }
}

int group_formation_point(float *to, int id, int index)
{
    int result = 0;
    int i = 0;
    Group *group = group_for_id(id);
    if (!group) {
        return 0;
    }
    if (!group->state) {
        return 0;
    }
    Vector *point = group->formation_selected;
    if (!point) {
        return 0;
    }
    while (GROUP_POINTS_END_W != point->w) {
        if (i == index) {
            point_transform(to, &point->x,
                            &map_frames[map_frame_current].to_world);
            result = 1;
            break;
        }
        // @hack spelling: advance point alongside i instead of indexing
        point++;
        i++;
    }
    return result;
}

int group_facing_point(float *to, int id, int index)
{
    int result = 0;
    int i = 0;
    Group *group = group_for_id(id);
    if (!group) {
        return 0;
    }
    if (!group->state) {
        return 0;
    }
    Vector *point = group->facing_selected;
    if (!point) {
        return 0;
    }
    while (GROUP_POINTS_END_W != point->w) {
        if (i == index) {
            point_transform(to, &point->x,
                            &map_frames[map_frame_current].to_world);
            result = 1;
            break;
        }
        // @hack spelling: advance point alongside i instead of indexing
        point++;
        i++;
    }
    return result;
}

int group_member_count(int id)
{
    return group_members_find(0, 0, id, 0, 0);
}

int group_member_count_defeated(int id)
{
    return group_members_find(0, 0, id, 0, 1);
}
