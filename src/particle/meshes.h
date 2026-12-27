// the run of meshes each kind of effect and its particles go through
#ifndef PARTICLE_MESHES_H
#define PARTICLE_MESHES_H

// the kinds that have a run, from 0
#define EFFECT_MESH_KINDS 163

struct EffectMeshes {
    short first; // the first and the last mesh of the run
    short last;
    short period; // steps per mesh. particles need a nonzero period
    short life; // the steps a new effect of the kind lives
};

extern EffectMeshes effect_meshes[EFFECT_MESH_KINDS];

#ifdef NGB_ARM64
// the row an effect of kind reads. a kind from EFFECT_MESH_KINDS up gets what
// follows effect_meshes on the xbox
EffectMeshes &effect_kind_meshes(unsigned char kind);
#define EFFECT_KIND_MESHES(kind) effect_kind_meshes(kind)
#else
#define EFFECT_KIND_MESHES(kind) effect_meshes[kind]
#endif

#endif
