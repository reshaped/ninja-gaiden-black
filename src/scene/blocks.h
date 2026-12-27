#ifndef SCENE_BLOCKS_H
#define SCENE_BLOCKS_H

// block IDs in the scene file's Pack
enum SceneBlock {
    SCENE_BLOCK_COMMANDS = 2,
    SCENE_BLOCK_CAMERA_PATHS = 4,
    SCENE_BLOCK_LIGHTING = 5, // a LightingFile (lighting/lighting.h)
    SCENE_BLOCK_FOG = 6, // a FogFile (lighting/fog.h)
    SCENE_BLOCK_MORPH_SCRIPTS = 7,
    SCENE_BLOCK_STAGED_PROGRAMS = 8 // a SceneStagedPrograms
};

#endif
