// shared scroll slots let a new piece continue the last piece's texture scroll
#ifndef STAGE_PIECE_SCROLL_H
#define STAGE_PIECE_SCROLL_H

struct Stage;

#define SCROLL_SLOTS 4
#define SCROLL_POSITIONS 30

struct ScrollSlot {
    unsigned char used;
    char pad_1;
    unsigned short stage_id; // of the piece whose scroll it keeps
    unsigned short mesh;
    char pad_6[2];
    // pack moving texture coordinates in animation order, u before v for each
    // stage. stop at capacity, except that v can spill one slot past the end
    float positions[SCROLL_POSITIONS];
};

extern ScrollSlot scroll_slots[SCROLL_SLOTS];
// 0 while the pyramid, the SOBJ_PY_PYRMD, is in move 6, 7 or 8, and 1 in any
// other move. the pyramid's stage sets it (stage/set/pyramid.h)
extern unsigned char pyramid_move_not_6_8;

// each start runs for a piece in use with data. it takes up the scroll of the
// slots that the data lists, and frees them. the piece's new kind runs the step
// of the same name

void piece_scroll_start(Stage *stage, int stage_index, int index);
// store an active piece and save its scroll in a slot. missing data, a missing
// node or a full slot table can prevent saving
void piece_scroll_step(Stage *stage, int stage_index, int index);
void piece_scroll_by_pyramid_start(Stage *stage, int stage_index, int index);
// the same, for a piece with a node, which shows only while
// pyramid_move_not_6_8 is set. it isn't stored while it is hidden, nor in the
// step that shows it
void piece_scroll_by_pyramid_step(Stage *stage, int stage_index, int index);

#endif
