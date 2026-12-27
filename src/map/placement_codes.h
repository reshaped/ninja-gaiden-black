// placement bytecodes shared by the map loader and the native file reader
#ifndef MAP_PLACEMENT_CODES_H
#define MAP_PLACEMENT_CODES_H

// a placement's test. a _CHAPTER test compares the placement's chapter word
// with the chapter being played. any other test passes
#define PLACEMENT_TEST_END (-1) // no placement, but the list's end
#define PLACEMENT_IN_CHAPTER 0x81000002
#define PLACEMENT_FROM_CHAPTER 0x81000003
#define PLACEMENT_TO_CHAPTER 0x81000004

// a music area's commands. a region is a corner and a size, three floats each.
// a turned one adds three angles in degrees, about x, y and z
#define PLACEMENT_REGION 0x81000005
#define PLACEMENT_TURNED_REGION 0x81000006
// the music of the regions since the last PLACEMENT_REGION_MUSIC
#define PLACEMENT_REGION_MUSIC 0x81000007

// a placement's commands, each a word and then its operands, a word each.
// PLACEMENT_UNIT clears the template (event/template.h), the commands after it
// fill the template in, and PLACEMENT_PLACE makes it a unit
#define PLACEMENT_GROUP_DATA 0x81000008 // a group and its setup's index
#define PLACEMENT_UNIT 0x81000009 // a family and a kind
#define PLACEMENT_NUMBER 0x8100000a
#define PLACEMENT_TAG 0x8100000b
#define PLACEMENT_SIDE 0x8100000c // for a character or an item
#define PLACEMENT_POSITION 0x8100000d // in the map's space
// a choice, as PLACEMENT_FIXED is, and the offset from map_file_base of a list
// of MapPlacementPoint. only the map's start may use it: room_placements_run
// takes the offset for an address
#define PLACEMENT_POSITION_LISTED 0x8100000e
// angles (math/angle.h) about x, y and z, turned about y, then x, then z
#define PLACEMENT_TURN 0x8100000f
// the same for a list of MapPlacementAngles, and only in the map's start
#define PLACEMENT_TURN_LISTED 0x81000010
// a PLACEMENT_ONE_OF_, a position and a turn. the unit takes the first place it
// is offered so, and each later one that the PLACEMENT_ONE_OF_ chooses
#define PLACEMENT_PLACE_ONE_OF 0x81000011
// the move the unit starts in, or for a character the slot of one
// (UNIT_START_SLOT, unit/unit.h)
#define PLACEMENT_START_MOVE 0x81000012
// choice and offset of a MOVE_NONE-terminated list of start moves or slots
#define PLACEMENT_START_MOVE_LISTED 0x81000013
#define PLACEMENT_INFO_BYTE 0x81000014 // for an object or an item
#define PLACEMENT_LEFT_ITEM 0x81000015 // the item the unit leaves
#define PLACEMENT_SLOT_ITEM 0x81000016 // a character's slot and its item
#define PLACEMENT_DECISION_BYTE 0x81000017 // for a character
#define PLACEMENT_GROUP 0x81000018 // for a character
// a family, a kind and the row of files (file/rows.h) the kind takes, up to
// the next PLACEMENT_PLACE
#define PLACEMENT_KIND_ROW 0x81000019
// a character's health word, below HEALTH_WORDS (character/info.h), and its
// health, which is also the most it holds
#define PLACEMENT_HEALTH_WORD 0x8100001a
// a character's points, which are also the most it holds
#define PLACEMENT_POINTS 0x8100001b
// the family, kind and number of the unit to hang from, and its part
#define PLACEMENT_HANG 0x8100001c
#define PLACEMENT_COLORING 0x8100001d
// make the template a unit. nothing reads its one operand
#define PLACEMENT_PLACE 0x8100001e
#define PLACEMENT_END 0x8100001f

// choose among the offered positions. distance tests compare map coordinates
// to the player's world position, so a transformed map can change the result
#define PLACEMENT_ONE_OF_FARTHEST 0 // when it is farther from the player
#define PLACEMENT_ONE_OF_NEAREST 1 // when it is nearer to the player
#define PLACEMENT_ONE_OF_AT_RANDOM 2 // at random, the later the likelier

// a list command's choice of an entry by map_entrance. any other is random
#define PLACEMENT_FIXED 1

// the words of a MapPlacement before and after its chapter word
#define PLACEMENT_HEAD_WORDS 2 // the test and the stage
#define PLACEMENT_TAIL_WORDS 7 // the box and the commands
#define PLACEMENT_BOX_WORDS 6

#endif
