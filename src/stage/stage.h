// map rooms control visibility. MAP_SECTION_SPACE places the stage pieces
#ifndef STAGE_STAGE_H
#define STAGE_STAGE_H
#include "file/address.h"
#include "stage/piece.h"

struct Model;
struct Pack;
struct SoundBank;
struct StageCollision;

// missing stage slot
#define STAGE_NONE STAGES

// missing stage ID
#define STAGE_ID_NONE 0xffff

// stage_build's results
#define STAGE_BUILD_DONE 1
#define STAGE_BUILD_ID_TAKEN 0 // ID already in use
// missing model file or exhausted model pool
#define STAGE_BUILD_NO_MODEL (-1)

// stage_files_bind resolves the stage's FileRow against loaded files
struct Stage {
    StagePiece pieces[STAGE_PIECES];
    FileAddress fourth_file_address; // 0 for none. nothing reads the file
    Model *model; // second file, shared by the pieces
    // the fifth file, or null
    union {
        SoundBank *bank;
        FileAddress bank_address;
    };
    // the block at the end of the second file, or null
    union {
        StageCollision *collision;
        FileAddress collision_address;
    };
    // the first file, the stage's blocks (stage/block.h), or null
    union {
        Pack *pack;
        FileAddress pack_address;
    };
    // the model of the third file, or null. nothing draws it
    Model *second_model;
    // a StageId or an id the data file adds, or 0 while free
    unsigned short id;
    unsigned short count; // number of placed pieces
    unsigned short map; // map ID at build time
    unsigned char used; // 1 while in use
    // SPACE_COMMAND_KEPT_PIECE prevents streaming from unloading this stage
    unsigned char kept;
    unsigned char map_frame; // MapFrame index
    char pad_6021[0xf];
};

extern Stage stages[STAGES];

// first matching ID or STAGE_NONE. ID 0 can match a free slot
unsigned char stage_find(unsigned short id);
// @hack type: stage_find_inline returns char. it could return unsigned char
// like stage_find
inline char stage_find_inline(unsigned short id)
{
    unsigned char i;
    if (id >= STAGE_ID_NONE) {
        return STAGE_NONE;
    }
    for (i = 0; i < STAGES; i++) {
        if (id == stages[i].id) {
            break;
        }
    }
    return i;
}
// zero-based occurrence of mesh, or -1. searches every slot, including
// unused slots that still contain mesh 0
int stage_piece_find_by_mesh(Stage *stage, int mesh, int n);

// commands must be MAP_SECTION_SPACE from the current map frame. load the
// stage files first. map only sets Stage.map
//
// returns a STAGE_BUILD_ result. the caller must ensure a slot is free and
// limit the stage to STAGE_PIECES or the build overruns the arrays
int stage_build(unsigned short map, unsigned short id,
                const unsigned int *commands);
// release the models and free the stage slot
void stage_unload(Stage *stage);

// active pieces own a draw node unless the mesh is missing or the node
// pool is full
void stage_piece_use(Stage *stage, unsigned char index, bool used);
// hide all pieces of a loaded stage. a full STAGE_PIECES array loops forever
void stage_pieces_hide(unsigned short id);

#endif
