#include <stdlib.h>
#include <time.h>
#include "camera/view.h"
#include "file/directory.h"
#include "file/partition.h"
#include "game/boot.h"
#include "input/gamepad.h"
#include "math/matrix_stack.h"
#include "model/alpha_fade.h"
#include "model/cloth.h"
#include "model/material_fade.h"
#include "model/model.h"
#include "model/morph.h"
#include "render/graphics.h"
#include "render/mesh_pass.h"
#include "render/texture_animation.h"
#include "render/vertex_buffer_pool.h"
#include "system/heap.h"
#include "system/main.h"

// byte offsets and sizes within system_state.blocks[1]
#define VERTEX_BUFFER_POOL_SIZE 0x1e0000
#define CLOTH_HEAP_START VERTEX_BUFFER_POOL_SIZE
#define CLOTH_HEAP_SIZE 0xc000
#define MATERIAL_FADES_START (CLOTH_HEAP_START + CLOTH_HEAP_SIZE)
#define MATERIAL_FADES_SIZE 0x5800
#define DIRECTORY_BUFFER_START (MATERIAL_FADES_START + MATERIAL_FADES_SIZE)
#define DIRECTORY_BUFFER_SIZE 0xe800

int unread_9b1890;
int unread_9b18a0;
int unread_9b1910;
int unread_9b1980;
int unread_9b19f0;

int dat_c0606c = 0; // never reassigned

void game_systems_init(void)
{
    gamepads_open();
    srand(time(0));
    matrix_stack_reset();
    gamma_set(1.0F, 0.0F, 0.0F);
    partitions_reset();
    camera_reset();
    // @hack spelling: advance a pointer alongside i instead of using models[i]
    // and models[MODELS - 1]
    Model *model = models;
    for (int i = 0; i < MODELS - 1; i++, model++) {
        model->use = 0;
    }
    model->use = -1;
    texture_animations_reset();
    unread_9b18a0 = 0;
    unread_9b1910 = 0;
    unread_9b1980 = 0;
    unread_9b19f0 = 0;
    unread_9b1890 = dat_c0606c;
    morphs_reset();
    alpha_fades_reset();
    // @bug memory: offsets assume the full requested block size. if
    // physical_blocks_allocate returns less, the directory buffer overruns the
    // allocation first
    directory_load((char *)system_state.blocks[1].address +
                       DIRECTORY_BUFFER_START,
                   DIRECTORY_BUFFER_SIZE);
    vertex_buffer_pool_create(system_state.blocks[1].address,
                              VERTEX_BUFFER_POOL_SIZE);
    cloth_heap =
        heap_create((char *)system_state.blocks[1].address + CLOTH_HEAP_START,
                    CLOTH_HEAP_SIZE);
#ifdef NGB_ARM64
    // the original 176-byte records contain a model pointer
    static MaterialFade storage[MATERIAL_FADES_SIZE / 176];
    material_fades_init(storage, sizeof(storage));
#else
    material_fades_init(
        (MaterialFade *)((char *)system_state.blocks[1].address +
                         MATERIAL_FADES_START),
        MATERIAL_FADES_SIZE);
#endif
    bump_pixel_shader_create();
}
