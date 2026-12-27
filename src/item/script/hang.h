#ifndef ITEM_SCRIPT_HANG_H
#define ITEM_SCRIPT_HANG_H

// select items by attachment and category or ID
enum ItemHangingMatch {
    ITEM_HANGING_ON_UNIT_CATEGORY, // on the unit, of category id
    ITEM_HANGING_ON_UNIT_ITEM, // on the unit, of item id
    ITEM_HANGING_ON_CARRIER_CATEGORY, // on its carrier, of category id
    ITEM_HANGING_ON_CARRIER_ITEM // on its carrier, of item id
};

// ITEM_COMMAND_REQUEST_HUNG
struct ItemHangingMoveCommand {
    unsigned short code;
    unsigned short id;
    unsigned char match; // an ItemHangingMatch
    char pad_5;
    unsigned short move;
    unsigned short in_move; // required move, or zero for any
    char pad_a[2];
};

// optional filters on character contacts
enum ItemAttachCharacters {
    // skip a character that rejects the hit unless this item just hit it
    ITEM_ATTACH_SKIP_NOT_STRUCK = 1,
    ITEM_ATTACH_ANSWERED_ONLY // require an attachment answer (1, 2 or 7)
};

#define ITEM_ATTACH_OFF 0xffff

// each target kind has its own destination move. ITEM_ATTACH_OFF excludes that
// kind
struct ItemAttachNearestCommand {
    unsigned short code;
    unsigned short stage_point_move;
    unsigned short character_move;
    unsigned short unit_point_move;
    unsigned short item_move;
    unsigned short characters; // an ItemAttachCharacters
};

// ITEM_COMMAND_ATTACH_TO_OWNER
struct ItemAttachCommand {
    unsigned short code;
    unsigned short skip; // nonzero to do nothing
    unsigned short move; // the move whose ItemAttachment hangs the unit
    char pad_6[2];
};

// ITEM_COMMAND_LET_GO_OBJECT
struct ItemLetGoCommand {
    unsigned short code;
    unsigned char how; // an OBJECT_LET_GO_ value
    char pad_3;
};

#define ITEM_SPAWN_ANY_NUMBER 0xff // choose the lowest free number

// ITEM_COMMAND_SPAWN
struct ItemSpawnCommand {
    short code;
    short hang; // 1 attaches the object to carrier
    // spawn position in world coordinates. attachment reuses it as a local
    // offset from part 0
    float position[3];
    char pad_10[12];
    unsigned short kind; // an ObjectKind
    unsigned char number; // a Unit.number, or ITEM_SPAWN_ANY_NUMBER
    char pad_1f;
    unsigned char move;
    char pad_21[7];
    unsigned short carrier; // UNITS or higher selects the current item
    char pad_2a[2];
};

// ITEM_COMMAND_GIVE_ITEM
struct ItemGiveCommand {
    unsigned short code;
    unsigned char key; // the carry key that brings its unit out
    char pad_3;
    unsigned char item;
    char pad_5[3];
};

// choose each placement field independently
enum ItemMakeFrom {
    ITEM_MAKE_GIVEN, // the command
    // use the point and rotation saved by ITEM_COMMAND_KEEP_POINT. carrier_from
    // selects the first owner and owner_from selects the command's owner
    ITEM_MAKE_KEPT,
    ITEM_MAKE_LIKE_UNIT, // copy the current item's field
    // current item supplies the pose, carries the new item and owns it
    ITEM_MAKE_ON_UNIT,
    // apply the command's local offset and rotation to the current item.
    // position_from sets both, matrix_from does nothing. carrier_from and
    // owner_from each select the current item
    ITEM_MAKE_IN_UNIT_SPACE
};

// ITEM_COMMAND_MAKE_ITEM: an ItemPlacement
struct ItemMakeCommand {
    unsigned short code;
    unsigned short item;
    unsigned char unit;
    char pad_5;
    unsigned short move;
    unsigned char side;
    unsigned char info_byte;
    unsigned char carrier;
    unsigned char owner;
    unsigned char position_from; // each an ItemMakeFrom
    unsigned char matrix_from; // may replace the turn position_from set
    unsigned char carrier_from;
    unsigned char owner_from;
    float position[3];
    float degrees[3]; // about x, y and z. the turn about z comes first
};

// ITEM_COMMAND_DETACH_TO_ROOT_OFFSET
struct ItemDetachCommand {
    unsigned short code;
    char pad_2[2];
    float root_offset[3]; // the unit's Unit.root_offset
    char pad_10[12];
};

// ITEM_COMMAND_KEEP_POINT's value that keeps the next point
#define ITEM_KEEP_NEXT_POINT 1

// unless a move is pending, choose the nearest enabled contact and use
// the command's move for that target kind. a character with an attachment
// answer wins ties and can reach beyond ITEM_SEARCH_FAR. if it wins, the
// item category and answer override the move
//
// arrows skip TRANSITION_HIT_STRIKE objects and those that pass
// object_features_have_debris_without_clear. RULE_ARROW_ATTACH_OVERRIDE
// selects move 0xf even for ARW03
//
// stage hits, removal moves and failed attachments pull the item back from the
// contact point. against a character or item, a stationary item can double its
// position because the fallback adds its current and previous positions. point
// hits keep the last surface even if a nearer point wins
//
// if no target wins after a rejected hit, shuriken in the four moves
// listed by SYURI_REACTS_TO_NOT_STRUCK can request SYURI_NOT_STRUCK_MOVE
int item_command_attach_nearest(struct ItemAttachNearestCommand **at);
// attach at the item's current position. requires an owner
void item_command_attach_to_owner(struct ItemAttachCommand **at);
// look up the move and carrier in the current item's attachments. return
// zero if missing. a fixed attachment supplies the pose and requires the
// item to be on that carrier already
//
// ITEM_CARRIER_ANY anchors the item at point, keeps its rotation and
// makes the carrier its owner. on characters and objects, PART_ATTACH
// items and arrows keep the chosen hang_part. ITEM_ARW10 on an object
// uses the attachment's part. SOBJ_ZP_HATCH003 offsets the anchor by
// the part's translation
int item_unit_attach(unsigned char carrier, unsigned char index,
                     unsigned short move, const float *point);
// detach and copy the root offset from the command
void item_command_detach_to_root_offset(struct ItemDetachCommand **at);

// release an attached object using object_let_go
void item_command_let_go_object(struct ItemLetGoCommand **at);
// request the move for every matching item. matching by carrier includes the
// current item. if the current item is unattached, all unattached items pass
// the carrier check
void item_command_request_hung(struct ItemHangingMoveCommand **at);
// spawn an object and optionally attach it. the attachment uses an
// uninitialized rotation and writes past units if creation failed
void item_command_spawn(struct ItemSpawnCommand **at);
// create an item owned by the current unit. this uses slot 0 of the character
// hand at the same record index and clears that hand's counts
void item_command_give_item(struct ItemGiveCommand **at);
void item_command_make_item(struct ItemMakeCommand **at);
// save the current position or, for ITEM_KEEP_NEXT_POINT, the next point. this
// overwrites the velocity limit. the saved rotation is always matrix_base
void item_command_keep_point(struct ItemValueCommand **at);

// increment CharacterHand.brought for the owner. the index check wrongly
// excludes units at or above CHARACTERS
void item_command_count_for_owner(struct ItemBareCommand **at);
// clear the first slot on the original owner that holds this item
void item_command_uncarry(struct ItemBareCommand **at);

#endif
