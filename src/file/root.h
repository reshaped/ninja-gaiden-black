// root directory for game files
#ifndef FILE_ROOT_H
#define FILE_ROOT_H

extern char game_root[64]; // game_start sets it

// write game_root and then name to path. name must not lie in path's memory
void root_path_join(char *path, const char *name);

#endif
