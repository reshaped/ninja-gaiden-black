// the scene player's C commons, load_list_kept and world_paused

#include "file/list.h"
#include "scene/scene.h"

unsigned short scene_wait_action;

unsigned short scene_wait_kind;

unsigned short scene_wait_operand;

struct FileList load_list_kept;

unsigned int scene_clock;

unsigned char world_paused;

unsigned short scene_current;
