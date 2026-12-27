#ifndef CHARACTER_FILE_CHECK_H
#define CHARACTER_FILE_CHECK_H

struct UnitFile;

// empty transition programs, move lists and action lists that overrun the next
// entry or trailing table. also empty programs without a recognized move
// choice. disable reaction groups with no catch-all or invalid class 6 rules
void unit_file_check(UnitFile *file);

#endif
