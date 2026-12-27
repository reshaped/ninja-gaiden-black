// morph weights interpolate between a base shape and target shapes over several
// steps. each node has one morph per morph file, selected by key
#ifndef MODEL_MORPH_H
#define MODEL_MORPH_H

struct Model;
struct ModelFile;
struct ModelNode;
struct MorphScriptRun;
struct MorphSpring;
struct PassStates;
struct Unit;
struct Vector;

#define MORPH_WEIGHTS 12

// a morph's kind
#define MORPH_KIND_KEPT 1 // node_morphs_fade skips it unless paused
#define MORPH_KIND_SPRING 2 // a spring on the part drives its weights

enum MorphCommandKind {
    MORPH_COMMAND_END = 0,
    // aim weight `index` at value over `count` steps, and the others at 0
    MORPH_COMMAND_SELECT = 1,
    MORPH_COMMAND_WEIGHTS = 2 // aim each of `weights`, and no other
};

struct MorphCommandWeight {
    unsigned short index;
    unsigned short time; // in steps, or 0 for 16
    float value;
};

struct MorphCommand {
    unsigned short kind; // a MorphCommandKind
    unsigned short size; // in bytes, from this command to the next
    int time; // the step it runs on, from 0 at the script's start
    unsigned short index;
    unsigned short count;
    union {
        float value;
        MorphCommandWeight weights[1]; // count of them
    };
};

// a script that aims the weights of the morph of its mesh and key
struct MorphScript {
    char magic[4];
    // a pulse's script has 1 and 60 in these. nothing reads them
    int unk_4;
    int unk_8;
    char name[0x20];
    int hold; // a pulse's script has -1 here while it runs, else 0
    unsigned short mesh_index;
    unsigned short key;
    MorphCommand commands[1]; // up to a MORPH_COMMAND_END
};

// a block of MODEL_SECTION_MORPHS: a mesh's base shape, the targets its
// weights blend it toward, and the vertices that take the positions. offsets
// are from its start
struct MorphFile {
    char magic[4]; // begins with M
    int targets; // the offset of the targets' offsets
    char unk_8[4];
    unsigned short kind; // MORPH_KIND_
    char unk_e[2];
    int mesh_index;
    unsigned short key;
    char unk_16[2];
    int parts; // the offset of the parts' table
    int sources; // the offset of the base shape
    union {
        unsigned int target_count;
        unsigned short weight_count; // target_count's low half
    };
};

typedef void (*MorphClearFunction)(void *argument);

// a call to make as a morph is cleared
struct MorphClearCall {
    MorphClearCall *next;
    void *argument;
    MorphClearFunction function; // or null
};

struct Morph {
    char used;
    char aimed; // a weight was aimed since the last step
    // for even and odd frames, nonzero until their vertices are written
    unsigned char changed[2];
    unsigned short kind; // MORPH_KIND_
    char pad_6[2];
    Morph *next; // of the node
    MorphFile *file;
    MorphScriptRun *runs; // the scripts it is running
    union {
        MorphClearCall *clear_calls;
        MorphSpring *springs; // each begins with its MorphClearCall
    };
    unsigned short mesh_index;
    unsigned short key;
    unsigned short unk_1c; // set to 0. nothing reads it
    unsigned short count; // of its weights. it must be MORPH_WEIGHTS at most
    float weights[MORPH_WEIGHTS];
    float steps[MORPH_WEIGHTS]; // weight changes per step
    float targets[MORPH_WEIGHTS];
    // override the blend with explicit positions. set point_count and both
    // changed flags. the override lasts until both buffers update or a weight
    // gets a new target. allow an extra point for each part beyond the last
    // populated part
    const Vector *points;
    unsigned short point_count;
};

inline bool morph_script_is_valid(MorphScript *script)
{
    return script->magic[0] == 'M' && script->magic[1] == 'S' &&
           script->magic[2] == 'C' && script->magic[3] == 0;
}

// free every morph, but make no clear calls. no node may still have morphs
void morphs_reset(void);
// create a linked list of morphs for the mesh with all weights at zero. return
// its head or null. exhausting the shared pool of 32 leaves a partial list
Morph *morphs_make(ModelFile *file, int mesh_index);
// free a list of morphs. it ends their scripts and makes their clear calls
void morphs_clear(Morph *first);
// run every morph's scripts and move its weights a step. a weight stays
// between -0.5 and 1.5. it returns 1
int morphs_step(void);
// have the node's draw first write the morphs that changed to its vertices.
// it returns the node's states, which the caller must keep
PassStates *node_morphs_queue(ModelNode *node, PassStates *states);

// key selects a morph on the node. nonpositive times default to 16 steps.
// integer results are 1 for success and 0 for failure, including a missing key
// or a free unit. unit functions require a model except
// unit_morph_scripts_remove

// end the morph's scripts, and aim `weight` at value and its other weights at
// 0. a weight the morph doesn't have ends the scripts alone, and returns 0
int node_morph_select(ModelNode *node, int key, unsigned int weight,
                      float value, int time);
// select on each node of the mesh, up to the first that fails. it returns 1
// for a mesh without nodes too
int model_morphs_select(Model *model, unsigned int mesh_index, int key,
                        unsigned int weight, float value, int time);
// select on every node of the mesh. it returns 1 if any was done
int unit_morph_select(Unit *unit, unsigned int mesh_index, int key,
                      unsigned int weight, float value, int time);

// raise the selected weight to 1 over rise steps, then lower it to 0 over fall
// steps. target zero for the other weights. up to 16 pulse scripts can run at
// once, alongside existing scripts. a missing weight returns 1 without changing
// any targets
int node_morph_pulse(ModelNode *node, int key, int weight, int rise, int fall);
// pulse every node of the mesh. it returns 1 if any was done
int unit_morph_pulse(Unit *unit, unsigned int mesh_index, int key, int weight,
                     int rise, int fall);

// run a script on the matching mesh and morph key. replace cancels only scripts
// added with replace. holds clears the script's hold on completion. keep the
// script alive throughout playback. a mesh mismatch or 32 active scripts
// prevents startup
int node_morph_script_add(ModelNode *node, MorphScript *script, char replace,
                          char holds);
// end every script of the node's morphs. their weights stay as aimed
int node_morph_scripts_remove(ModelNode *node);
// run a script, with `replace`, on the unit's first used part that has the
// script's mesh
int unit_morph_script_add(Unit *unit, MorphScript *script);
// end every script of the unit's used parts
int unit_morph_scripts_remove(Unit *unit);

// aim every weight of the node's morphs at 0 over 16 steps, which ends their
// scripts. it passes over a morph aimed since the last step, and a
// MORPH_KIND_KEPT one unless the world is paused
int node_morphs_fade(ModelNode *node);
// fade the morphs of all the unit's nodes. it does nothing, and returns 1, for
// a model whose first node isn't of mesh 0
int unit_morphs_fade(Unit *unit);

// only the first morph of a used part's node can have a spring. there are 32
// springs in all, and once they run out a morph is left without one

// put the unit's springs at rest, as its parts now stand
void unit_morph_springs_start(Unit *unit);
void units_morph_springs_start(void);
// move every unit's springs by how its parts moved, and set their morphs'
// weights. a morph without a spring yet is given one, at rest
void units_morph_springs_step(void);

#endif
