// relocates a scene file. each part's offsets count from its own start

#ifdef NGB_ARM64
#include "pack_bindings.h"
#endif
#include "file/pack.h"
#include "lighting/lighting.h"
#include "scene/scene.h"

#ifdef NGB_ARM64
void scene_file_relocate(Pack *pack, int bytes)
{
    ngb::bind_scene(pack, bytes);
}
#else
void scene_file_relocate(Pack *pack)
{
    LightingFile *lighting =
        (LightingFile *)pack_find(pack, SCENE_BLOCK_LIGHTING);
    if (lighting) {
        lighting_file_relocate(lighting, (int)lighting);
    }
    FogFileOffsets *fog = (FogFileOffsets *)pack_find(pack, SCENE_BLOCK_FOG);
    if (fog) {
        if (fog->fogs) {
            fog->fogs += (int)fog;
        }
        if (fog->fogs_second_half) {
            fog->fogs_second_half += (int)fog;
        }
    }
    SceneStagedPrograms *programs =
        (SceneStagedPrograms *)pack_find(pack, SCENE_BLOCK_STAGED_PROGRAMS);
    if (programs) {
        scene_staged_programs_relocate(programs);
    }
}
#endif
