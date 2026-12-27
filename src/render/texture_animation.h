// a mesh part can scroll a texture or cycle through a list of textures
#ifndef RENDER_TEXTURE_ANIMATION_H
#define RENDER_TEXTURE_ANIMATION_H

struct D3DTexture;
struct Matrix;
struct ModelFile;
struct PassStates;
struct TextureAnimationData;
struct TextureAnimationSet;

#define TEXTURE_ANIMATION_STAGES 4

// the flags of a stage with a list
#define TEXTURE_ANIMATION_RUNNING 0x1
// the first draw uses the entry past the end of the texture list
#define TEXTURE_ANIMATION_BACKWARD 0x2
// end-of-list behaviour. setting both bits stops the stage
#define TEXTURE_ANIMATION_END 0xc
// it stops, one entry outside the list, and draws that
#define TEXTURE_ANIMATION_END_STOP 0x0
#define TEXTURE_ANIMATION_END_LOOP 0x4
#define TEXTURE_ANIMATION_END_BOUNCE 0x8 // the last entry shows twice

// one part's animation. its arrays are by texture stage
struct TextureAnimation {
    TextureAnimation *next; // in its set
    TextureAnimationSet *set;
    int pool_index;
    int ticked_frame; // the frame_count that a stage last ticked in
    Matrix *scrolls[TEXTURE_ANIMATION_STAGES]; // in matrix_pool
    float u[TEXTURE_ANIMATION_STAGES]; // the scroll so far
    float v[TEXTURE_ANIMATION_STAGES];
    float u_speed[TEXTURE_ANIMATION_STAGES]; // added to u at each tick
    float v_speed[TEXTURE_ANIMATION_STAGES];
    unsigned short ticks; // of all the stages, since a list last moved
    unsigned short part; // the part's index in its mesh
    unsigned short periods[TEXTURE_ANIMATION_STAGES]; // ticks per list advance
    // 1 when a tick is due
    unsigned short pending[TEXTURE_ANIMATION_STAGES];
    short list_indices[TEXTURE_ANIMATION_STAGES]; // where each list is at
    // byte offsets to each stage's data in the part record
    unsigned short offsets[TEXTURE_ANIMATION_STAGES];
    // texture counts per list
    unsigned char counts[TEXTURE_ANIMATION_STAGES];
    unsigned char flags[TEXTURE_ANIMATION_STAGES];
    unsigned char list_mask; // a bit for each stage with a list
    unsigned char scroll_mask; // a bit for each stage that scrolls
    unsigned short index; // in its set
    int free;
};

// the animations of one mesh's parts
struct TextureAnimationSet {
    TextureAnimationSet *next; // in a chain of sets taken together
    TextureAnimation *first;
    int pool_index;
    unsigned short count; // of animations
    // 1 where data's records were pointers already as the set was made
    unsigned short relocated;
    D3DTexture *textures; // the model file's, which the lists index
    TextureAnimationData *data;
    ModelFile *file;
    unsigned short mesh; // the mesh's index in file
    int free;
};

struct TextureAnimationsOwner {
    int set_count; // always 1
    TextureAnimationSet *set;
    int free;
};

// the pools
#define TEXTURE_ANIMATIONS 0x500
#define TEXTURE_ANIMATION_SETS 0x200
#define TEXTURE_ANIMATION_OWNERS 0x180

// empty the pools
void texture_animations_reset(void);
// return null for a mesh without animations. exhausting the owner, set or
// animation pool also triggers DebugBreak and returns null. animation
// exhaustion leaks the owner until texture_animations_reset
TextureAnimationsOwner *texture_animations_make(ModelFile *file, int mesh);
// only texture_animations_queue accepts a null owner

// tick every animation of owner
void texture_animations_tick(TextureAnimationsOwner *owner);
// advance the selected animation. each stage scrolls or selects a texture from
// its list at the configured interval.
//
// after the first tick only the lowest running stage becomes due, once per
// frame. the first running stage that is still waiting stops the update for
// itself and all subsequent stages
void texture_animation_tick(TextureAnimation *animation,
                            TextureAnimationSet *set, int index);
// texture_animations_tick in line
//
// @hack link: effect updates require this tick to stay inline
__forceinline void texture_animations_tick_inline(TextureAnimationsOwner *owner)
{
    TextureAnimationSet *set = owner->set;
    if (!set) {
        return;
    }
    TextureAnimation *animation = set->first;
    for (unsigned int i = 0; i < set->count && animation; i++) {
        texture_animation_tick(animation, set, i);
        animation = animation->next;
    }
}
void texture_animations_scroll_reset(TextureAnimationsOwner *owner);
// add draw states for each animated part. if either pool fills, later parts
// lose their texture changes and scrolling
void texture_animations_queue(PassStates **list, TextureAnimationsOwner *owner);
// free owner alone. release its set first, or the set is never freed
void texture_animations_owner_release(TextureAnimationsOwner *owner);
// free a chain of count sets, and their animations
void texture_animation_sets_release(TextureAnimationSet *set,
                                    unsigned int count);
// put each list at a random entry
void texture_animations_randomize(TextureAnimationsOwner *owner);
// have every scrolling stage move by u_speed and v_speed at each tick
void texture_animations_scroll_speed_set(TextureAnimationsOwner *owner,
                                         float u_speed, float v_speed);

#endif
