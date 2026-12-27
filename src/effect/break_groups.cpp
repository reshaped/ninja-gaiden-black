// the layouts by which a unit breaks into pieces

#include <string.h>
#include "effect/break.h"
#include "model/file.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "unit/unit.h"

#define LAYOUTS 8
#define PIECES 8
#define PIECE_PLACES 8 // for 7 nodes and a null

// each layout lists the variant nibbles for each piece. a nonzero nibble in a
// mesh command assigns that mesh to the corresponding group. NIBBLES_NEXT_PIECE
// separates pieces and NIBBLES_END ends the layout
#define NIBBLES_NEXT_PIECE 0xff
#define NIBBLES_END 8
#define NIBBLE_BITS 4
#define NIBBLE_MASK 0xf

unsigned char break_layout_0_nibbles[10] = {
#include "effect/break_groups/break_layout_0_nibbles.inc"
};

unsigned char break_layout_1_nibbles[10] = {
#include "effect/break_groups/break_layout_1_nibbles.inc"
};

unsigned char break_layout_2_nibbles[10] = {
#include "effect/break_groups/break_layout_2_nibbles.inc"
};

unsigned char break_layout_3_nibbles[10] = {
#include "effect/break_groups/break_layout_3_nibbles.inc"
};

unsigned char break_layout_4_nibbles[12] = {
#include "effect/break_groups/break_layout_4_nibbles.inc"
};

unsigned char break_layout_5_nibbles[12] = {
#include "effect/break_groups/break_layout_5_nibbles.inc"
};

unsigned char break_layout_6_nibbles[11] = {
#include "effect/break_groups/break_layout_6_nibbles.inc"
};

unsigned char break_layout_7_nibbles[16] = {
#include "effect/break_groups/break_layout_7_nibbles.inc"
};

unsigned char *break_layout_nibbles[LAYOUTS] = {
#include "effect/break_groups/break_layout_nibbles.inc"
};

// a layout's sides go to its pieces in turn, skipping those without nodes
unsigned char break_layout_0_sides[2] = {
#include "effect/break_groups/break_layout_0_sides.inc"
};

unsigned char break_layout_1_sides[2] = {
#include "effect/break_groups/break_layout_1_sides.inc"
};

unsigned char break_layout_2_sides[2] = {
#include "effect/break_groups/break_layout_2_sides.inc"
};

unsigned char break_layout_3_sides[2] = {
#include "effect/break_groups/break_layout_3_sides.inc"
};

unsigned char break_layout_4_sides[4] = {
#include "effect/break_groups/break_layout_4_sides.inc"
};

unsigned char break_layout_5_sides[4] = {
#include "effect/break_groups/break_layout_5_sides.inc"
};

unsigned char break_layout_6_sides[3] = {
#include "effect/break_groups/break_layout_6_sides.inc"
};

// @bug memory: a side short of layout 7's 8 pieces. when all 8 get nodes, the
// last reads its side from the byte past these
unsigned char break_layout_7_sides[7] = {
#include "effect/break_groups/break_layout_7_sides.inc"
};

unsigned char *break_layout_sides[LAYOUTS] = {
#include "effect/break_groups/break_layout_sides.inc"
};

void unit_break_into_pieces(Unit *unit, short layout, short lift, short size)
{
    Model *model = unit->model;
    ModelFileInfo *info = model_file_info(model->file);
    ModelNode *parts[PIECES][PIECE_PLACES];
    unsigned short count[PIECES];
    ModelNode *node = model_node_first(model, info->tilt_mesh_first);
    unsigned char *nibbles = break_layout_nibbles[layout];
    unsigned char *sides = break_layout_sides[layout];
    unsigned int end = node->mesh_index + info->tilt_mesh_count;
    memset(count, 0, sizeof(count));
    for (; node->mesh_index < end; node = node->first_of_next_mesh) {
        MeshCommand *command = &node->mesh->command;
        unsigned char *nibble = nibbles;
        unsigned short *piece_count = count;
        ModelNode *(*piece)[PIECE_PLACES] = parts;
        if (command->kind == MESH_COMMAND_HIDE) {
            for (; *nibble != NIBBLES_END; nibble++) {
                if (*nibble == NIBBLES_NEXT_PIECE) {
                    piece++;
                    piece_count++;
                } else if ((command->variant >> (*nibble * NIBBLE_BITS)) &
                           NIBBLE_MASK) {
                    (*piece)[(*piece_count)++] = node;
                    break;
                }
            }
        }
    }
    for (int i = 0; i < PIECES; i++) {
        if (count[i]) {
            parts[i][count[i]] = 0;
            unit_piece_throw(parts[i], size, unit, layout, *sides++, lift);
        }
    }
}
