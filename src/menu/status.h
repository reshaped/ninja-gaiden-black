// the status header under the inventory's tabs: the life meter, the money,
// the ITEM_CLLCT count and the collection. the collection is a row of the
// pieces held toward the next set of PIECES_SET.
//
// a raise is an item's use, animated over the header. it brings a piece into
// the row, spins the full row as a ring, or adds a segment to the points
// gauge
#ifndef MENU_STATUS_H
#define MENU_STATUS_H

#include "menu/tabs.h"

struct Sprite;

// draw the header at tabs' place, and take a step of any raise and of a
// level-up. it returns nonzero while one runs. request isn't read
int menu_status_step_draw(MenuTabs *tabs, const PageRequest *request);
// take the counts below from the inventory
void menu_status_counts_copy(void);
extern unsigned short status_cllct_count;
extern unsigned short status_nin_up_count; // nothing reads it

#define COLLECTION_RAISE_RING 9
// start the collection animation. mode is the new piece's zero-based row index
// or COLLECTION_RAISE_RING. inventory_sublist_return spends the usable item. at
// PIECES_MOST the item still gets spent but adds no piece. completing a set
// starts the ring animation and increases maximum health without spending a
// second item
void collection_raise_start(int mode);
// draw the collection at tabs' place, and take a step of its raise. it
// returns 1 while one runs, and 0 at its last step, even as a piece's raise
// starts the ring's. request isn't read
int collection_step_draw(MenuTabs *tabs, const PageRequest *request);
extern int collection_raise_active;
extern unsigned int collection_raise_steps; // the raise's steps taken
extern unsigned short collection_raise_mode;
extern unsigned short collection_raise_mode_before; // nothing reads it
extern int collection_raise_ending; // the ring's raise has raised the health
extern int collection_ring_follows; // the ring's raise follows a piece's

// start the raise of the points gauge: gauge_raise_sprite flies to the
// segment past the player's points_max, and gauge_raise_flash fades there
void gauge_raise_start(void);
// take a step of the gauge's raise while gauge_raise_active is set. near its
// end it spends the usable item by inventory_sublist_return and raises the
// player's points_max. it returns 0
int gauge_raise_step(void);
extern int gauge_raise_ending; // the gauge's raise has raised points_max
extern Sprite gauge_raise_flash;
extern Sprite gauge_raise_sprite;

#endif
