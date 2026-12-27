// morph scripts set target weights. a change in weight updates the vertex
// positions in the node's own copies, not in its mesh

#include <d3d8.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <xbox.h>
#include "file/pack.h"
#include "math/float_word.h"
#include "math/scalar.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/model.h"
#include "model/morph.h"
#include "model/node.h"
#include "render/pass_states.h"
#include "render/vertex_buffer_pool.h"
#include "system/main.h"

#define MORPHS 32
#define MORPH_RUNS 32
#define PULSE_SCRIPTS 16
#define PULSE_SELECTS 2

#define MORPH_WEIGHT_MIN (-0.5F)
#define MORPH_WEIGHT_MAX 1.5F
#define MORPH_AIM_DEFAULT_STEPS 16 // for a time of 0 or less
#define MORPH_SCRIPT_HELD (-1)
#define MORPH_BLENDS 24 // the shapes one blend can take

// a MORPH_COMMAND_SELECT, at its own size
struct MorphPulseSelect {
    unsigned short kind;
    unsigned short size;
    int time;
    unsigned short index;
    unsigned short count;
    float value;
};
struct MorphPulseEnd {
    unsigned short kind;
    unsigned short size;
    int time;
};
// a MorphScript that raises a weight and lets it fall
struct MorphPulseScript {
    char magic[4];
    // set to 1 and 60. nothing reads them
    int unk_4;
    int unk_8;
    char name[0x20];
    int hold;
    unsigned short mesh_index;
    unsigned short key;
    MorphPulseSelect selects[PULSE_SELECTS];
    MorphPulseEnd end;
};
// a script that a morph is running
struct MorphScriptRun {
    char used;
    char replaceable; // a new replaceable run ends this one
    char holds; // release the script hold when the run ends
    MorphScript *script;
    int step; // elapsed steps, compared with command time
    MorphScriptRun *next;
    MorphScriptRun *previous;
    Morph *morph;
};
// one vertex run affected by a morph
struct MorphFilePart {
    int unk_0;
    // the offset, from here, of a list of vertices for each position: a count
    // and then that many indices. a count of 0 ends the lists
    int vertex_lists;
    char unk_8[0x10];
    unsigned int stride; // of the run's vertices, in bytes
    unsigned int offset; // of the position in a vertex, in bytes
    short copy_index; // run index in the node's vertex_copies
};
struct MorphPartTable {
    int unk_0;
    int offsets; // table-relative offset to part offsets
    char unk_8[0xc];
    unsigned int count;
};
// three floats per position. the base shape stores positions and all other
// shapes store offsets from the base
struct MorphShapePart {
    int unk_0;
    int positions; // the floats' offset, from here
};
// a table of a shape's parts, or of a target's shapes
struct MorphTable {
    int unk_0;
    int offsets; // table-relative offset to entry offsets
    int unk_8;
    unsigned int count;
};
struct MorphBlend {
    float weight;
    MorphTable *shape;
};

MorphScriptRun morph_runs[MORPH_RUNS];

MorphPulseScript pulse_scripts[PULSE_SCRIPTS];

Morph morphs[MORPHS];

int morph_base_write(ModelNode *node, MorphFile *file);
int morph_blend_write(const unsigned int *targets, ModelNode *node,
                      MorphFile *file, const float *weights,
                      unsigned int count);
int morph_points_write(ModelNode *node, MorphFile *file, const Vector *points,
                       int point_count);
Morph *morph_unused(void);
MorphScriptRun *morph_run_unused(void);
int morph_run_end(MorphScriptRun *run);
int morph_script_release(MorphScript *script);
int morph_select(Morph *morph, unsigned int weight, float value, int time);
int morph_runs_step(Morph *morph);

// have the weight reach target in `time` steps, which must not be 0
inline void morph_weight_aim(Morph *morph, int i, float target, int time)
{
    morph->targets[i] = target;
    morph->steps[i] = (target - morph->weights[i]) / time;
}

static inline MorphPulseScript *pulse_script_unused(void)
{
    MorphPulseScript *found = 0;
    MorphPulseScript *script;
    int i;
    for (i = 0, script = pulse_scripts; i < PULSE_SCRIPTS; i++, script++) {
        if (!script->hold) {
            found = script;
            break;
        }
    }
    return found;
}

// the four below return null for an index past the table's end

static inline MorphFilePart *morph_file_part(MorphPartTable *parts,
                                             unsigned int i)
{
    if (i >= parts->count) {
        return 0;
    }
    return (MorphFilePart *)((char *)parts +
                             ((int *)((char *)parts + parts->offsets))[i]);
}

static inline MorphShapePart *morph_shape_part(MorphTable *shape,
                                               unsigned int i)
{
    if (i >= shape->count) {
        return 0;
    }
    return (MorphShapePart *)((char *)shape +
                              ((int *)((char *)shape + shape->offsets))[i]);
}

static inline MorphTable *morph_target_shape(MorphTable *target, unsigned int i)
{
    if (i >= target->count) {
        return 0;
    }
    return (MorphTable *)((char *)target +
                          ((int *)((char *)target + target->offsets))[i]);
}

static inline MorphTable *morph_target(MorphFile *file, unsigned int i)
{
    if (i >= file->target_count) {
        return 0;
    }
    return (MorphTable *)((char *)file +
                          ((int *)((char *)file + file->targets))[i]);
}

// aim one weight, unless the morph doesn't have it
static inline void morph_weight_aim_checked(Morph *morph, unsigned int weight,
                                            float value, int time)
{
    if (weight < morph->count) {
        if (time <= 0) {
            time = MORPH_AIM_DEFAULT_STEPS;
        }
        morph->aimed = 1;
        morph->point_count = 0;
        morph->points = 0;
        morph_weight_aim(morph, weight, value, time);
    }
}

void morphs_reset(void)
{
    int i;
    Morph *morph;
    for (i = 0, morph = morphs; i < MORPHS; i++, morph++) {
        morph->used = 0;
        morph->aimed = 0;
        morph->changed[0] = morph->changed[1] = 0;
        morph->next = 0;
        morph->file = 0;
        morph->runs = 0;
        morph->clear_calls = 0;
        morph->point_count = 0;
        morph->points = 0;
    }
    MorphScriptRun *run;
    for (i = 0, run = morph_runs; i < MORPH_RUNS; i++, run++) {
        run->used = 0;
        run->replaceable = 1;
        run->script = 0;
        run->holds = 0;
        run->step = 0;
        run->next = 0;
        run->previous = 0;
        run->morph = 0;
    }
    MorphPulseScript *script;
    for (i = 0, script = pulse_scripts; i < PULSE_SCRIPTS; i++, script++) {
        // later random draws depend on all four calls
        //
        // @hack redundant: clear the script header twice and initialize hold
        // and the first command before overwriting both
        memset(script, 0, sizeof(MorphPulseScript));
        memset(script, 0, offsetof(MorphPulseScript, selects[0].index));
        script->magic[0] = 'M';
        script->magic[1] = 'S';
        script->magic[2] = 'C';
        script->magic[3] = 0;
        script->unk_4 = 1;
        script->unk_8 = 60;
        script->hold = rand() & 0xff;
        script->hold |= (rand() & 0xff) << 8;
        script->hold |= (rand() & 0xff) << 16;
        script->hold |= (rand() & 0xff) << 24;
        script->selects[0].kind = MORPH_COMMAND_END;
        script->selects[0].size = sizeof(MorphPulseEnd);
        script->selects[0].time = 0;
        script->name[0] = 'N';
        script->name[1] = 'U';
        script->name[2] = 'L';
        script->name[3] = 'L';
        script->name[4] = 0;
        script->hold = 0;
        for (int j = 0; j < PULSE_SELECTS; j++) {
            script->selects[j].kind = MORPH_COMMAND_SELECT;
            script->selects[j].size = sizeof(MorphPulseSelect);
            script->selects[j].time = 0;
        }
        script->end.kind = MORPH_COMMAND_END;
        script->end.time = 0;
    }
}

Morph *morphs_make(ModelFile *file, int mesh_index)
{
    Morph *first = 0;
    Pack *section = 0;
    if (file->pack.count > MODEL_SECTION_MORPHS) {
        section = pack_child_at(&file->pack, MODEL_SECTION_MORPHS);
    }
    if (!section) {
        return 0;
    }
    pack_relocate(section);
    // @hack spelling: the unsigned count is tested with <= 0, not == 0
    if (section->count <= 0) {
        return 0;
    }
    Pack *list = pack_child_at(section, 0);
    if (!list) {
        return 0;
    }
    pack_relocate(list);
    int count = list->count;
    for (int i = 0; i < count; i++) {
        MorphFile *source = (MorphFile *)pack_child_at(list, i);
        if (!source || source->magic[0] != 'M' ||
            mesh_index != source->mesh_index) {
            continue;
        }
        Morph *morph = morph_unused();
        if (!morph) {
            return first;
        }
        morph->used = 1;
        morph->aimed = 0;
        morph->changed[0] = morph->changed[1] = 1;
        morph->kind = source->kind;
        morph->next = 0;
        morph->file = source;
        morph->runs = 0;
        morph->clear_calls = 0;
        morph->mesh_index = source->mesh_index;
        morph->key = source->key;
        morph->unk_1c = 0;
        morph->count = source->weight_count;
        morph->point_count = 0;
        morph->points = 0;
        for (int j = 0; j < MORPH_WEIGHTS; j++) {
            morph->weights[j] = 0.0F;
            morph->steps[j] = 0.0F;
            morph->targets[j] = 0.0F;
        }
        if (!first) {
            first = morph;
        } else {
            Morph *last;
            for (last = first; last->next; last = last->next)
                ;
            last->next = morph;
        }
    }
    return first;
}

void morphs_clear(Morph *first)
{
    Morph *next = first;
    while (next) {
        Morph *morph = next;
        next = morph->next;
        morph->next = 0;
        morph->used = 0;
        morph->aimed = 0;
        morph->changed[0] = morph->changed[1] = 0;
        morph->file = 0;
        while (morph->runs) {
            morph_run_end(morph->runs);
        }
        while (morph->clear_calls) {
            MorphClearCall *call = morph->clear_calls;
            morph->clear_calls = call->next;
            if (call->function) {
                call->function(call->argument);
            }
        }
        morph->point_count = 0;
        morph->points = 0;
    }
}

int model_morphs_select(Model *model, unsigned int mesh_index, int key,
                        unsigned int weight, float value, int time)
{
    if (!model) {
        return 0;
    }
    for (ModelNode *node = model_node_first(model, mesh_index); node;
         node = node->next_of_mesh) {
        if (!node_morph_select(node, key, weight, value, time)) {
            return 0;
        }
    }
    return 1;
}

int node_morph_select(ModelNode *node, int key, unsigned int weight,
                      float value, int time)
{
    if (!node) {
        return 0;
    }
    for (Morph *morph = node->morphs; morph; morph = morph->next) {
        if (node->mesh_index == morph->mesh_index && key == morph->key) {
            while (morph->runs) {
                morph_run_end(morph->runs);
            }
            return morph_select(morph, weight, value, time);
        }
    }
    return 0;
}

int node_morph_pulse(ModelNode *node, int key, int weight, int rise, int fall)
{
    if (!node) {
        return 0;
    }
    MorphPulseScript *script = pulse_script_unused();
    if (!script) {
        return 0;
    }
    script->hold = MORPH_SCRIPT_HELD;
    script->mesh_index = node->mesh_index;
    script->key = key;
    script->selects[0].time = 0;
    script->selects[0].index = weight;
    script->selects[0].count = rise;
    script->selects[0].value = 1.0F;
    script->selects[1].time = rise;
    script->selects[1].index = weight;
    script->selects[1].count = fall;
    script->selects[1].value = 0.0F;
    if (!node_morph_script_add(node, (MorphScript *)script, 0, 1)) {
        morph_script_release((MorphScript *)script);
        return 0;
    }
    return 1;
}

int morphs_step(void)
{
    int i;
    Morph *morph;
    for (i = 0, morph = morphs; i < MORPHS; i++, morph++) {
        if (!morph->used) {
            continue;
        }
        morph_runs_step(morph);
        for (int j = 0; j < MORPH_WEIGHTS; j++) {
            if (0.0F == morph->steps[j]) {
                continue;
            }
            float before = morph->weights[j];
            morph->weights[j] += morph->steps[j];
            if (float_abs(morph->steps[j] * 0.5F) >
                float_abs(morph->targets[j] - morph->weights[j])) {
                morph->steps[j] = 0.0F;
                morph->weights[j] = morph->targets[j];
            }
            morph->weights[j] = morph->weights[j] > MORPH_WEIGHT_MAX
                                    ? MORPH_WEIGHT_MAX
                                    : morph->weights[j];
            morph->weights[j] = morph->weights[j] < MORPH_WEIGHT_MIN
                                    ? MORPH_WEIGHT_MIN
                                    : morph->weights[j];
            if (before != morph->weights[j]) {
                morph->changed[0] = morph->changed[1] = 1;
            }
        }
        morph->aimed = 0;
    }
    return 1;
}

// whether this frame's vertices are out of date. the node can be null
int node_morphs_changed(ModelNode *node)
{
    int result = 0;
    if (node && node->morphs) {
        int frame = system_state.frame_count & 1;
        for (Morph *morph = node->morphs; morph; morph = morph->next) {
            if (node->mesh_index == morph->mesh_index &&
                morph->changed[frame]) {
                result = 1;
                break;
            }
        }
    }
    return result;
}

// write the changed morphs to this frame's vertices. only weights above 0 are
// blended. it returns 1 if there was one to write
int node_morphs_write(ModelNode *node)
{
    if (!node) {
        return 0;
    }
    int written = 0;
    int frame = system_state.frame_count & 1;
    for (Morph *morph = node->morphs; morph; morph = morph->next) {
        if (!morph->changed[frame]) {
            continue;
        }
        if (morph->point_count && morph->points) {
            morph_points_write(node, morph->file, morph->points,
                               morph->point_count);
        } else {
            unsigned int targets[MORPH_WEIGHTS];
            float weights[MORPH_WEIGHTS];
            unsigned int count = 0;
            for (unsigned int i = 0; i < MORPH_WEIGHTS; i++) {
                if (morph->weights[i] > 0.0F) {
                    targets[count] = i;
                    weights[count] = morph->weights[i];
                    count++;
                }
            }
            if (count == 0) {
                morph_base_write(node, morph->file);
            } else {
                morph_blend_write(targets, node, morph->file, weights, count);
            }
        }
        morph->changed[frame] = 0;
        written = 1;
        if (!morph->changed[0] && !morph->changed[1]) {
            morph->point_count = 0;
            morph->points = 0;
        }
    }
    return written;
}

PassStates *node_morphs_queue(ModelNode *node, PassStates *states)
{
    PassStates *head;
    if (states) {
        head = states;
    } else {
        head = 0;
    }
    if (node_morphs_changed(node)) {
        PassStates *mesh_states =
            pass_states_find_or_add(&head, PASS_STATES_MESH);
        if (mesh_states) {
            StateCommand *command = &state_commands[state_command_count++];
            if (state_command_count < STATE_COMMANDS) {
                // @hack redundant: next cleared, which the store below sets
                command->next = 0;
                command->kind = STATE_CALL;
                command->stage = STATE_STAGE_NONE;
                command->first = (StateWord)STATE_CALLBACK(node_morphs_write);
                command->second = (StateWord)node;
                command->next = mesh_states->before;
                mesh_states->before = command;
                return head;
            }
        }
        // @bug memory: returning the old list head strands the new PassStates
        // until draw_task clears the pool
        return states;
    }
    return head;
}

int node_morph_script_add(ModelNode *node, MorphScript *script, char replace,
                          char holds)
{
    if (!script || !node) {
        return 0;
    }
    if (!morph_script_is_valid(script)) {
        return 0;
    }
    if (script->mesh_index != node->mesh_index) {
        return 0;
    }
    Morph *morph;
    for (morph = node->morphs; morph; morph = morph->next) {
        if (script->mesh_index == morph->mesh_index &&
            script->key == morph->key) {
            break;
        }
    }
    if (!morph) {
        return 0;
    }
    MorphScriptRun *run = morph_run_unused();
    if (!run) {
        return 0;
    }
    run->used = 1;
    run->replaceable = replace;
    run->holds = holds;
    run->script = script;
    run->step = 0;
    run->previous = 0;
    run->next = 0;
    run->morph = morph;
    // @hack redundant: morph->runs tested before and after runs are removed
    if (!morph->runs) {
        morph->runs = run;
        return 1;
    }
    MorphScriptRun *each = morph->runs;
    while (each) {
        MorphScriptRun *next = each->next;
        if (each->replaceable && replace) {
            morph_run_end(each);
        }
        each = next;
    }
    if (!morph->runs) {
        morph->runs = run;
        return 1;
    }
    MorphScriptRun *last;
    for (each = morph->runs; each; each = each->next) {
        last = each;
    }
    last->next = run;
    run->previous = last;
    return 1;
}

int node_morph_scripts_remove(ModelNode *node)
{
    if (!node) {
        return 0;
    }
    for (Morph *morph = node->morphs; morph; morph = morph->next) {
        MorphScriptRun *run = morph->runs;
        while (run) {
            MorphScriptRun *next = run->next;
            morph_run_end(run);
            run = next;
        }
    }
    return 1;
}

// write the base shape, which must have every part. it returns 0 for a node
// without vertex copies
int morph_base_write(ModelNode *node, MorphFile *file)
{
    if (!node->vertex_copies) {
        return 0;
    }
    if (!file) {
        return 0;
    }
    MorphPartTable *parts = (MorphPartTable *)((char *)file + file->parts);
    MorphTable *base = (MorphTable *)((char *)file + file->sources);
    for (unsigned int i = 0; i < parts->count; i++) {
        MorphFilePart *part = morph_file_part(parts, i);
        MorphShapePart *source = morph_shape_part(base, i);
        float *position = (float *)((char *)source + source->positions);
        unsigned short *list =
            (unsigned short *)((char *)part + part->vertex_lists);
        unsigned int stride = part->stride;
        unsigned int offset = part->offset;
        VertexCopies *copy = node->vertex_copies;
        if (!copy) {
            break;
        }
        for (int n = part->copy_index; n; n--) {
            copy = copy->next;
        }
        D3DResource *buffer = &copy->copies[system_state.frame_count & 1];
        XPhysicalProtect(vertex_buffer_data(buffer), copy->size,
                         PAGE_READWRITE);
        unsigned char *vertices = vertex_buffer_data(buffer);
        // @hack redundant: null test on an address with its high bit set
        if (!vertices) {
            break;
        }
        while (unsigned short vertex_count = *list) {
            float x = position[0];
            float y = position[1];
            float z = position[2];
            list++;
            position += 3;
            for (; vertex_count; vertex_count--) {
                float *to = (float *)(vertices + *list * stride + offset);
                list++;
                to[0] = x;
                to[1] = y;
                to[2] = z;
            }
        }
    }
    return 1;
}

// for qsort, the heaviest first
int morph_blends_compare(const void *a, const void *b)
{
    const MorphBlend *first = (const MorphBlend *)a;
    const MorphBlend *second = (const MorphBlend *)b;
    if (second->weight > first->weight) {
        return 1;
    }
    if (first->weight > second->weight) {
        return -1;
    }
    return 0;
}

// add each target to the base shape with its own weight. a single shape
// scales directly. for n shapes, shape k peaks at (k + 1) / n. interpolate
// between neighbours and use only the last shape at weights of 1 or more
//
// missing vertex copies, targets or shape parts return 0 without undoing
// earlier writes
int morph_blend_write(const unsigned int *targets, ModelNode *node,
                      MorphFile *file, const float *weights, unsigned int count)
{
    MorphBlend blends[MORPH_BLENDS];
    float shares[MORPH_BLENDS];
    float *positions[MORPH_BLENDS];
    if (!node->vertex_copies) {
        return 0;
    }
    if (!file) {
        return 0;
    }
    MorphBlend *blend = blends;
    for (int i = 0; i < MORPH_BLENDS; i++, blend++) {
        blend->weight = 0.0F;
        blend->shape = 0;
    }
    unsigned int blend_count = 0;
    for (unsigned int i = 0; i < count; i++) {
        float weight = weights[i];
        if (weight > MORPH_WEIGHT_MAX) {
            weight = MORPH_WEIGHT_MAX;
        } else if (weight < MORPH_WEIGHT_MIN) {
            weight = MORPH_WEIGHT_MIN;
        } else if (0.0F == weight) {
            continue;
        }
        MorphTable *target = morph_target(file, targets[i]);
        if (!target) {
            return 0;
        }
        // @hack spelling: for an unsigned count, <= 0 and == 0 are equivalent
        if (target->count <= 0) {
            continue;
        }
        if (target->count == 1) {
            blends[blend_count].weight = weight;
            blends[blend_count].shape = morph_target_shape(target, 0);
            if (blends[blend_count].shape && ++blend_count >= MORPH_BLENDS) {
                break;
            }
            continue;
        }
        float near;
        float far;
        unsigned int first;
        unsigned int second;
        if (weight >= 1.0F) {
            near = 1.0F;
            far = 0.0F;
            first = target->count - 1;
            second = 0;
        } else {
            float span = 1.0F / target->count;
            float shapes = 1.0F / span;
            first = (unsigned int)FLOAT_WORD((weight * shapes));
            near = (weight - first * span) * shapes;
            if (first == 0) {
                far = 0.0F;
                second = 0;
            } else {
                second = first - 1;
                far = 1.0F - near;
            }
        }
        if (near > 0.0F) {
            blends[blend_count].weight = near;
            blends[blend_count].shape = morph_target_shape(target, first);
            if (blends[blend_count].shape && ++blend_count >= MORPH_BLENDS) {
                break;
            }
        }
        if (far > 0.0F) {
            blends[blend_count].weight = far;
            blends[blend_count].shape = morph_target_shape(target, second);
            if (blends[blend_count].shape && ++blend_count >= MORPH_BLENDS) {
                break;
            }
        }
    }
    // @hack redundant: the blend weights clamped to their existing range
    unsigned int k;
    for (k = 0; k < blend_count; k++) {
        blends[k].weight = blends[k].weight > MORPH_WEIGHT_MAX
                               ? MORPH_WEIGHT_MAX
                               : blends[k].weight;
        blends[k].weight = blends[k].weight < MORPH_WEIGHT_MIN
                               ? MORPH_WEIGHT_MIN
                               : blends[k].weight;
    }
    if (blend_count > 1) {
        for (k = 0; k < blend_count - 1; k++) {
            // @hack redundant: every counted blend has a shape
            if (!blends[k].shape) {
                blends[k].weight = 0.0F;
                continue;
            }
            for (unsigned int j = k + 1; j < blend_count; j++) {
                if (blends[k].shape == blends[j].shape) {
                    float weight = blends[k].weight;
                    weight += blends[j].weight;
                    blends[k].weight = weight;
                    blends[j].weight = 0.0F;
                }
            }
        }
        qsort(blends, blend_count, sizeof(MorphBlend), morph_blends_compare);
        // keep the first nonpositive weight too. it can be zero after merging
        // duplicate shapes, or negative for a single-shape target
        for (k = 0; k < blend_count; k++) {
            if (blends[k].weight <= 0.0F) {
                blend_count = k + 1;
                break;
            }
        }
    } else if (0.0F == blends[0].weight) {
        // @hack redundant: a lone blend skipped the merge and still has its
        // original nonzero weight. only an empty list reaches this store
        blend_count = 0;
    }
    if (blend_count == 0 || 0.0F == blends[0].weight) {
        return morph_base_write(node, file);
    }
    MorphPartTable *parts = (MorphPartTable *)((char *)file + file->parts);
    MorphTable *base = (MorphTable *)((char *)file + file->sources);
    for (unsigned int i = 0; i < parts->count; i++) {
        MorphFilePart *part = morph_file_part(parts, i);
        MorphShapePart *source = morph_shape_part(base, i);
        if (!part || !source) {
            break;
        }
        float *position = (float *)((char *)source + source->positions);
        unsigned short *list =
            (unsigned short *)((char *)part + part->vertex_lists);
        unsigned int stride = part->stride;
        unsigned int offset = part->offset;
        VertexCopies *copy = node->vertex_copies;
        if (!copy) {
            break;
        }
        for (int n = part->copy_index; n; n--) {
            copy = copy->next;
        }
        D3DResource *buffer = &copy->copies[system_state.frame_count & 1];
        XPhysicalProtect(vertex_buffer_data(buffer), copy->size,
                         PAGE_READWRITE);
        unsigned char *vertices = vertex_buffer_data(buffer);
        // @hack redundant: null test on an address with its high bit set
        if (!vertices) {
            break;
        }
        unsigned short vertex_count;
        if (blend_count == 1) {
            MorphShapePart *shape = morph_shape_part(blends[0].shape, i);
            if (!shape) {
                return 0;
            }
            float *toward = (float *)((char *)shape + shape->positions);
            float weight = blends[0].weight;
            while ((vertex_count = *list) != 0) {
                float x = toward[0] * weight + position[0];
                float y = toward[1] * weight + position[1];
                float z = toward[2] * weight + position[2];
                list++;
                position += 3;
                toward += 3;
                for (; vertex_count; vertex_count--) {
                    float *to = (float *)(vertices + *list * stride + offset);
                    list++;
                    to[0] = x;
                    to[1] = y;
                    to[2] = z;
                }
            }
            continue;
        }
        unsigned int s;
        for (s = 0; s < blend_count; s++) {
            MorphShapePart *shape = morph_shape_part(blends[s].shape, i);
            if (!shape) {
                return 0;
            }
            positions[s] = (float *)((char *)shape + shape->positions);
            const float &weight = +blends[s].weight;
            shares[s] = weight;
        }
        while ((vertex_count = *list) != 0) {
            float x = position[0];
            float y = position[1];
            float z = position[2];
            list++;
            position += 3;
            for (s = 0; s < blend_count; s++) {
                x += shares[s] * *positions[s]++;
                y = (y + (shares[s] * *positions[s]++));
                z = (z + ((shares[s] * *positions[s]++)));
            }
            for (; vertex_count; vertex_count--) {
                float *to = (float *)(vertices + *list * stride + offset);
                list++;
                to[0] = x;
                to[1] = y;
                to[2] = z;
            }
        }
    }
    return 1;
}

// write consecutive points across the parts in order. return 0 if the node has
// no vertex copies
int morph_points_write(ModelNode *node, MorphFile *file, const Vector *points,
                       int point_count)
{
    if (!node->vertex_copies) {
        return 0;
    }
    if (!file) {
        return 0;
    }
    if (!points) {
        return 0;
    }
    MorphPartTable *parts = (MorphPartTable *)((char *)file + file->parts);
    for (unsigned int i = 0; i < parts->count; i++) {
        MorphFilePart *part = morph_file_part(parts, i);
        unsigned short *list =
            (unsigned short *)((char *)part + part->vertex_lists);
        unsigned int stride = part->stride;
        unsigned int offset = part->offset;
        VertexCopies *copy = node->vertex_copies;
        if (!copy) {
            break;
        }
        for (int n = part->copy_index; n; n--) {
            copy = copy->next;
        }
        D3DResource *buffer = &copy->copies[system_state.frame_count & 1];
        XPhysicalProtect(vertex_buffer_data(buffer), copy->size,
                         PAGE_READWRITE);
        unsigned char *vertices = vertex_buffer_data(buffer);
        // @hack redundant: null test on an address with its high bit set
        if (!vertices) {
            break;
        }
        while (unsigned short vertex_count = *list) {
            float x = points->x;
            float y = points->y;
            float z = points->z;
            list++;
            for (; vertex_count; vertex_count--) {
                float *to = (float *)(vertices + *list * stride + offset);
                list++;
                to[0] = x;
                to[1] = y;
                to[2] = z;
            }
            point_count--;
            points++;
            // @bug memory: running out of points ends this part alone. each
            // part after it still reads a point, past the array's end
            if (point_count <= 0) {
                break;
            }
        }
    }
    return 1;
}

Morph *morph_unused(void)
{
    Morph *found = 0;
    Morph *morph;
    int i;
    for (i = 0, morph = morphs; i < MORPHS; i++, morph++) {
        if (!morph->used) {
            found = morph;
            break;
        }
    }
    return found;
}

MorphScriptRun *morph_run_unused(void)
{
    MorphScriptRun *found = 0;
    MorphScriptRun *run;
    int i;
    for (i = 0, run = morph_runs; i < MORPH_RUNS; i++, run++) {
        if (!run->used) {
            found = run;
            break;
        }
    }
    return found;
}

// unlink the run, release its hold on the script and free the run
int morph_run_end(MorphScriptRun *run)
{
    if (run->previous) {
        run->previous->next = run->next;
    } else if (run->morph) {
        run->morph->runs = run->next;
    }
    if (run->next) {
        run->next->previous = run->previous;
    }
    run->previous = 0;
    run->next = 0;
    run->morph = 0;
    if (run->holds) {
        MorphScript *script = run->script;
        if (script && morph_script_is_valid(script) &&
            script->hold == MORPH_SCRIPT_HELD) {
            script->hold = 0;
        }
        run->holds = 0;
    }
    run->script = 0;
    run->step = 0;
    run->replaceable = 1;
    run->used = 0;
    return 1;
}

int morph_script_release(MorphScript *script)
{
    if (!morph_script_is_valid(script)) {
        return 0;
    }
    if (script->hold != MORPH_SCRIPT_HELD) {
        return 0;
    }
    script->hold = 0;
    return 1;
}

// aim the weight at value and the others at 0. it returns 0 for a weight that
// the morph doesn't have
int morph_select(Morph *morph, unsigned int weight, float value, int time)
{
    if (!morph) {
        return 0;
    }
    if (weight >= morph->count) {
        return 0;
    }
    if (time <= 0) {
        time = MORPH_AIM_DEFAULT_STEPS;
    }
    morph->aimed = 1;
    morph->point_count = 0;
    morph->points = 0;
    for (int i = 0; i < MORPH_WEIGHTS; i++) {
        if (weight == i) {
            morph_weight_aim(morph, i, value, time);
        } else {
            morph_weight_aim(morph, i, 0.0F, time);
        }
    }
    return 1;
}

// execute commands scheduled for this step. finish each script after its last
// command
int morph_runs_step(Morph *morph)
{
    MorphScriptRun *run = morph->runs;
    while (run) {
        MorphScriptRun *next = run->next;
        if (!run->used || !run->script) {
            morph_run_end(run);
            run = next;
            continue;
        }
        MorphCommand *command = run->script->commands;
        int last = -1;
        while (command->kind != MORPH_COMMAND_END) {
            if (run->step == command->time) {
                switch (command->kind) {
                case MORPH_COMMAND_SELECT:
                    morph_select(morph, command->index, command->value,
                                 command->count);
                    break;
                case MORPH_COMMAND_WEIGHTS:
                    for (int i = 0; i < command->count; i++) {
                        morph_weight_aim_checked(morph,
                                                 command->weights[i].index,
                                                 command->weights[i].value,
                                                 command->weights[i].time);
                    }
                    break;
                }
            }
            if (last < command->time) {
                last = command->time;
            }
            command = (MorphCommand *)((char *)command + command->size);
        }
        if (++run->step > last) {
            morph_run_end(run);
        }
        run = next;
    }
    return 1;
}
