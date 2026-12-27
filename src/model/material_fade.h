// a fade blends a model's material colors toward a color set in the file.
// each frame it queues colors on the nodes that use them, leaving the
// materials unchanged
#ifndef MODEL_MATERIAL_FADE_H
#define MODEL_MATERIAL_FADE_H

#include "file/pack.h"
#include "model/file.h"
#include "model/material.h"

struct Model;

// each colour set packs coloring_count MeshLighting entries followed by
// user_count MeshPartRef entries. the second MODEL_EXTRA_COLOR_SETS table
// supplies their counts
struct ColorSetSize {
    unsigned short coloring_count;
    short user_count;
};

// return the sizes, one for each set, or null for a pack without them
inline ColorSetSize *color_set_sizes(Pack *sets)
{
    if (sets->offsets == sets->second_table) {
        return 0;
    }
    return (ColorSetSize *)((char *)sets + sets->second_table);
}

struct MeshPartRef {
    unsigned short mesh_index;
    unsigned short part;
};

// the parts that the set colors. there are user_count of them, which can run
// past the array
//
// @hack type: a struct the size of a MeshLighting, so indexing by
// coloring_count steps past the colorings, not a MeshPartRef pointer past them
struct ColorSetUsers {
    MeshPartRef parts[sizeof(MeshLighting) / sizeof(MeshPartRef)];
};

// MaterialFade.curve determines how much of the starting colour remains
#define MATERIAL_FADE_FREE 0 // the fade isn't in use
#define MATERIAL_FADE_LINEAR 1 // left / total
#define MATERIAL_FADE_SQRT 2 // the square root of left / total
#define MATERIAL_FADE_SQUARE 3 // the square of left / total
#define MATERIAL_FADE_HELD (-1) // ended, and holding its coloring
// add any of these bits to defer the fade until all active fades on the set
// finish
#define MATERIAL_FADE_AFTER 0xff00

// MaterialFade.flags
#define MATERIAL_FADE_CHAINED 0x1 // start next when this fade ends
#define MATERIAL_FADE_WAITING 0x2 // it waits for the fade before it to end
#define MATERIAL_FADE_STARTING 0x4 // it moves from the next frame on

struct MaterialFade {
    char curve;
    unsigned char flags;
    unsigned short set;
    Model *model;
    unsigned short coloring;
    unsigned short next; // the index of the fade chained after it
    unsigned short left; // in frames
    unsigned short total;
    MeshLighting from;
    MeshLighting colors; // as they are this frame
};

extern MaterialFade *material_fades;
extern int material_fade_capacity;
extern int material_fade_count; // those not MATERIAL_FADE_FREE

// return the file's color sets, or null
Pack *model_file_color_sets(ModelFile *file);
inline Pack *model_file_color_sets_inline(ModelFile *file)
{
    if (file->pack.count > MODEL_SECTION_EXTRAS) {
        Pack *extras = pack_child_at(&file->pack, MODEL_SECTION_EXTRAS);
        if (extras && extras->count > MODEL_EXTRA_COLOR_SETS) {
            return pack_child_at(extras, MODEL_EXTRA_COLOR_SETS);
        }
    }
    return 0;
}
// return the parts that use a set
ColorSetUsers *color_set_users(Pack *sets, int set);

// lay the pool over `size` bytes at memory, which must stay allocated
void material_fades_init(MaterialFade *memory, unsigned int size);
// move each fade on a frame, and queue its colors on its parts' nodes. a fade
// that ends holds its coloring, but one to coloring 0 is freed
void material_fades_step(void);

// material_fade_start and material_fades_start require a model with colour sets
// and a node for each mesh containing a part in those sets

// fade from the first part's colours. if the first part is unlit the
// starting colours can be stale. an interrupted fade supplies its current
// colours unless MATERIAL_FADE_AFTER queues this one behind it
//
// zero frames applies and holds the target immediately, including coloring 0.
// return the slot index or -1 if the pool is full
short material_fade_start(Model *model, unsigned short set,
                          unsigned short coloring, unsigned short curve,
                          unsigned short frames);
// material_fade_start for each set with coloring. it returns how many start
short material_fades_start(Model *model, unsigned short coloring,
                           unsigned short curve, unsigned short frames);

void material_fades_end(Model *model);
// remaining frames on the model's first fade, or 0
unsigned short material_fade_frames_left(Model *model);

#endif
