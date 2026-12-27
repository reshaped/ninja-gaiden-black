// skinned meshes sample the background from screen buffer 1
#ifndef RENDER_SKINNED_SHADER_H
#define RENDER_SKINNED_SHADER_H

struct ShaderPair;

// a pair for each count of blend weights that a mesh's vertices can have. null
// until skinned_shaders_init
extern ShaderPair *skinned_pair_unweighted;
extern ShaderPair *skinned_pair_one_weight;
extern ShaderPair *skinned_pair_two_weights;

// create any missing shader pairs
void skinned_shaders_init(void);
// per-pair draw callbacks. the cache must contain D3DTS_WORLD and one extra
// world matrix per blend weight
void skinned_states_set_unweighted(void *unused);
void skinned_states_set_one_weight(void *unused);
void skinned_states_set_two_weights(void *unused);

#endif
