#include <deque>
#include <string.h>
#include <string>
#include "file/root.h"

char game_root[64];

std::deque<std::string> unused_strings; // nothing uses it

// @hack link: nothing calls this instantiation. its throw makes the compiler
// emit the deleting destructor and copy constructor for out_of_range here
#ifndef NGB_ARM64
template void std::deque<std::string>::_Xran() const;
#endif

void root_path_join(char *path, const char *name)
{
    strcpy(path, game_root);
    strcat(path, name);
}
