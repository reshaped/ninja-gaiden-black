// each node stores its own lighting for the draw pass. the game combines the
// current lighting set with lights from groups, units and effects
#ifndef LIGHTING_NODE_LIGHT_H
#define LIGHTING_NODE_LIGHT_H

#include <d3d8types.h>

#include "lighting/light_group.h"
#include "unit/unit.h"

struct Model;
struct ModelFile;
struct ModelNode;
struct Stage;

enum NodeLightKind {
    NODE_LIGHT_OFF,
    NODE_LIGHT_DIRECTIONAL,
    NODE_LIGHT_POINT,
    NODE_LIGHT_SPOT
};

struct NodeLight {
    int kind; // a NodeLightKind
    float ambient[3]; // the node's ambient colour, in node light 0 alone
    float color[3];
    // game_light_set expects DirectionalLight angles. only cones use that
    // convention. other lights end up a quarter turn off about y
    int tilt;
    int turn;
    LightAttenuation attenuation;
    float position[3]; // in the world
    int unk_3c;
    float range;
    float theta; // a spot's angles, as LightCone's
    float phi;
    int unk_4c;
};

// the set comes first. group and unit lights share the next three slots. the
// final two hold one effect light from each PointLight group
#define NODE_LIGHT_FIRST_POINT LIGHTING_SET_LIGHTS
#define NODE_LIGHT_POINTS 3
#define NODE_LIGHT_EFFECT (NODE_LIGHT_FIRST_POINT + NODE_LIGHT_POINTS)
#define NODE_LIGHTS (NODE_LIGHT_EFFECT + 2)

extern NodeLight node_lights[NODE_LIGHTS];
// one flag per active slot
extern unsigned char node_lights_used[NODE_LIGHTS];

// emitting units at the last lighting_step. -1 ends the index list
extern unsigned int light_unit_count;
extern short light_units[UNITS + 1];

// characters and items fade one group when crossing between unit_groups
#define UNIT_LIGHT_GROUP_OUTSIDE 0 // in no group
// fade out the previous group and light the new one immediately. unlinked
// transitions cut the previous group and fade in the new one instead
#define UNIT_LIGHT_GROUP_LEAVING 1
// fade in the new group after cutting the previous one
#define UNIT_LIGHT_GROUP_ENTERING 2
#define UNIT_LIGHT_GROUP_INSIDE 3 // in a group, with no fade
#define UNIT_LIGHT_GROUP_FADE_STEPS 20

// indexed by unit
extern char unit_light_group[UNITS]; // an index in unit_groups, or -1
extern unsigned char unit_light_group_state[UNITS]; // a UNIT_LIGHT_GROUP_ value
extern unsigned char unit_light_group_fade[UNITS]; // the fade's steps left
// entering a group with a linked list when neither group names the other
extern unsigned char unit_light_group_unlinked[UNITS];

// optional rule restricting which stage meshes a unit lights. stage_id_count()
// marks an unset stage. the section key also names a mesh that always receives
// light
extern unsigned short unit_light_rule_id[UNITS];
extern unsigned short unit_light_rule_key[UNITS];
extern unsigned short *unit_light_rules[UNITS];

// read two words at a time until a rule decides whether to light the mesh
//
//     stage id, mesh             forbids the mesh, but allows it in an open
//                                LIGHT_RULE_ONLY section
//     LIGHT_RULE_ONLY, key       opens a section that forbids every mesh it
//                                doesn't list
//     LIGHT_RULE_EXCEPT, key     opens a section of meshes to forbid
//     LIGHT_RULE_NEVER, mesh     forbids the mesh in any stage
//     LIGHT_RULE_END             ends the rule
//
// only a matching key opens a section. pairs in unopened sections still
// exclude their meshes. after a section opens, the next section header ends
// the rule. unlisted meshes are allowed outside LIGHT_RULE_ONLY
#define LIGHT_RULE_ONLY 0x1000
#define LIGHT_RULE_EXCEPT 0x2000
#define LIGHT_RULE_NEVER 0x2fff
#define LIGHT_RULE_END 0x3000
#define LIGHT_RULE_NO_SECTION (-1) // while no section is open

// light copies retained so far this frame
extern unsigned int node_lights_kept_count;
extern int node_lights_kept_frame; // that frame, by system_state.frame_count
extern int unread_8b50b0;

// on the final step of a frame, copy lighting for each node until the pool
// fills. the copies last until the next frame. no lighting file means no update
//
// use the set and first enclosing group, plus at most one effect light per
// PointLight group. meshes rejected by mesh_is_lit use white ambient in place
// of the set and group
//
// emitting units compete for the remaining point slots. when space runs out,
// the nearest-light test can displace a unit in range with one outside it

// sample characters at PART_TREE_FOCUS and other units at their position.
// unless light_each_mesh is set, share one node's lighting across the model
//
// objects use stage lights. characters and items use unit lights and fade
// between groups according to their UNIT_LIGHT_GROUP_ state
void unit_model_light(int index);
// sample at the mesh centre, using the first mesh when light_each_mesh is
// clear. nodes without a matrix keep their previous lighting
//
// unlit meshes skip unit lights. with enough slots, unit rules apply regardless
// of distance. with too few slots, a forbidden unit light can slip through
void stage_node_light(struct Stage *stage, struct ModelNode *node);
// requires a node matrix. ignore unit light rules
void model_node_light(struct Model *model, struct ModelNode *node);
// always sample the node's own mesh. the set stays unrotated and even unlit
// meshes receive unit lights
void model_node_light_at_mesh(struct Model *model, struct ModelNode *node);
// a vertex run with both normals and colours disables lighting for the mesh
int mesh_is_lit(struct ModelFile *file, int index);
// return whether a unit's light rule lets its light reach a mesh of the stage
// whose id is stage_id
int unit_light_rule_allows(unsigned char unit, int stage_id, int mesh);

// a light of the device's, as game_light_set makes it from a node light
struct GameLight {
    D3DLIGHT8 light;
    float unk_68[3]; // nothing reads them
    char unk_74[4];
    int on;
};

#define GAME_LIGHTS 8

extern GameLight game_lights[GAME_LIGHTS];

// apply active lights, disable the rest and set ambient from slot 0. resets the
// world matrix to identity
void game_lights_apply(void);
// set specular to 30% of the light colour. slot 0 supplies ambient even when
// disabled. ignore invalid indices
void game_light_set(int index, const NodeLight *node_light);

#endif
