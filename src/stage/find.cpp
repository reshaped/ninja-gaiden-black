// finding a stage by its id, and a piece of a stage by its mesh

#include "stage/piece.h"
#include "stage/stage.h"

int stage_piece_find_by_mesh(Stage *stage, int mesh, int n)
{
    int found = -1;
    int count = 0;
    for (unsigned int i = 0; i < STAGE_PIECES; i++) {
        if (stage->pieces[i].mesh == mesh) {
            if (count == n) {
                found = i;
            }
            count++;
        }
    }
    return found;
}

unsigned char stage_find(unsigned short id)
{
    if (id >= STAGE_ID_NONE) {
        return STAGE_NONE;
    }
    unsigned char i;
    for (i = 0; i < STAGES; i++) {
        if (id == stages[i].id) {
            break;
        }
    }
    return i;
}
