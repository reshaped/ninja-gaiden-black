#pragma once
#include "profile.h"
#include <xbox.h>

// Start the game's own listing of its saves. The caller has checked that the
// function is save_list_read_thread.
void *start_listing(LPTHREAD_START_ROUTINE run, void *parameter);

// Pass one turn of the listing's wait.
void service_listing();

// How often the game has found the listing busy and done, and how often the
// listing has looked for another title's saves.
struct SaveListing {
    unsigned busy, done, mounts;
};
// Those of the last listing, or null until it has succeeded.
const SaveListing *finished_listing();
