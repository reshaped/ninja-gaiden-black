// water stages use a dock to update camera water effects, specks and puffs.
// underwater, the dock pass blends each frame into the next
#ifndef STAGE_DOCK_H
#define STAGE_DOCK_H

struct D3DTexture;
struct ModelFile;
struct Stage;

#define DOCKS 4
// the scroll_v that a pass starts with
#define DOCK_PASS_FIRST_SCROLL_V 0.004F

// a dock's pass. a draw lays texture, which holds the screen of the draw
// before, over the screen. the alpha comes from the scrolled texture. the draw
// then copies the screen into texture
struct DockPass {
    int on; // 1 while both textures are given. it draws only then
    // how many draws have copied the screen. while the world is paused, a draw
    // copies it only if a puzzle is running
    unsigned int frames;
    D3DTexture *scrolled;
    D3DTexture *texture;
    // per-draw change in u and v texture coordinates
    float scroll_u;
    float scroll_v;
};

struct Dock {
    int used;
    ModelFile *file; // the file of its stage's model. dock_find looks for it
    int map; // the map its stage was built for
    int particles_on; // 1 while the specks and puffs run
    // the meshes of the stage's model that each kind of speck and puff is drawn
    // as. no speck or puff is of kind 2
    int kind_2_mesh;
    int kind_1_mesh;
    int kind_0_mesh;
    int unk_1c; // nothing reads it
    DockPass pass;
    int unk_38; // nothing reads it
    int grid_started; // 1 while the pass has the screen grid running
};

// 1 to have the pass drawn once though the camera is out of the water.
// dock_pass_step clears it as it queues that draw
extern int dock_draw_again;

// free every dock, speck and puff, and clear the camera's water fogs and
// lighting
void docks_reset(void);
// take a dock for stage, whose model must be loaded. it does nothing when none
// is free. the index is never read
void dock_take(Stage *stage, int index);
// return stage's dock, or null. a null stage stands for the current map's
Dock *dock_find(Stage *stage);
// stop stage's pass and free its dock, if it has one
void dock_release(Stage *stage);
// step stage's dock, if it has one, once a step. while the player is afloat or
// under water in the dock's map, it clears focus_receivers_enabled too. the
// index is never read
void dock_step(Stage *stage, int index);

// turn on the specks and puffs of stage's dock, with the mesh of each kind
void dock_particles_set(Stage *stage, int kind_2_mesh, int kind_1_mesh,
                        int kind_0_mesh, int unk_1c);
// disable particles for this dock and clear the shared speck and puff pools
void dock_particles_reset(Dock *dock);
// start a puff at point, in the world, and gust the wind that carries the
// puffs. it does nothing when 200 are live
void dock_puff_start(const float *point);

// while the player is underwater, specks appear more often as air runs low
void dock_specks_emit(void);
void dock_specks_step(void);
void dock_puffs_step(void);
void dock_specks_queue(Dock *dock, Stage *stage);
void dock_puffs_queue(Dock *dock, Stage *stage);

// assign both pass textures and restart scrolling. a null texture disables the
// pass. an active screen grid keeps running and dock_pass_clear can no longer
// stop it
void dock_pass_set(Stage *stage, D3DTexture *scrolled, D3DTexture *texture);
// turn dock's pass off, and the screen grid with it
void dock_pass_clear(Dock *dock);
// dock_step's part that queues the pass, on a frame's last step. it runs the
// screen grid while the camera is under water
void dock_pass_step(Dock *dock);

inline void dock_particles_set_inline(Stage *stage, int kind_2_mesh,
                                      int kind_1_mesh, int kind_0_mesh,
                                      int unk_1c)
{
    Dock *dock = dock_find(stage);
    if (dock) {
        dock->particles_on = 1;
        dock->kind_2_mesh = kind_2_mesh;
        dock->kind_1_mesh = kind_1_mesh;
        dock->kind_0_mesh = kind_0_mesh;
        dock->unk_1c = unk_1c;
    }
}

inline void dock_pass_set_inline(Stage *stage, D3DTexture *scrolled,
                                 D3DTexture *texture)
{
    Dock *dock = dock_find(stage);
    if (dock) {
        dock->pass.frames = 0;
        dock->pass.scrolled = scrolled;
        dock->pass.texture = texture;
        dock->pass.scroll_u = 0.0F;
        dock->pass.scroll_v = DOCK_PASS_FIRST_SCROLL_V;
        dock->unk_38 = 1;
        dock->grid_started = 0;
        if (scrolled && texture) {
            dock->pass.on = 1;
        } else {
            dock->pass.on = 0;
        }
    }
}

// set the scroll of stage's pass, after dock_pass_set
inline void dock_pass_scroll_set(Stage *stage, int unk_38, float scroll_u,
                                 float scroll_v)
{
    Dock *dock = dock_find(stage);
    if (dock) {
        dock->pass.scroll_u = scroll_u;
        dock->pass.scroll_v = scroll_v;
        dock->unk_38 = unk_38;
    }
}

#endif
