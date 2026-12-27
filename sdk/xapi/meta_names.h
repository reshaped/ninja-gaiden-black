// names of XAPI metadata files and their keys. four XAPI object files each hold
// a copy, but only two read their copy
#ifndef XAPI_META_NAMES_H
#define XAPI_META_NAMES_H
#include <winnt.h>

// the byte-order mark a UTF-16 metadata file opens with, as a character
#define UNICODE_SIGNATURE 0xfeff

// one copy of the names. the lengths leave out the nulls. a file's name begins
// with a backslash, to follow its directory's path
typedef struct XapiMetaNames {
    char save_meta_name[14]; // the file that gives a saved game's name
    unsigned int save_meta_name_length;
    char title_meta_name[15]; // the file that gives the title's name
    unsigned int title_meta_name_length;
    char title_image_name[16]; // the file of the title's image
    unsigned int title_image_name_length;
    char save_image_name[15]; // image filename for this title's saves
    unsigned int save_image_name_length;
    char content_meta_name[17]; // the file of an XapiContentHeader
    unsigned int content_meta_name_length;
    WCHAR name_key[5]; // the key of a saved game's name
    WCHAR pad_72;
    WCHAR title_name_key[10]; // the key of the title's name
    char save_game_wildcard[2]; // matches every saved game's directory
    unsigned int save_game_wildcard_length;
    char content_wildcard[5]; // matches every content package's directory
    unsigned int content_wildcard_length;
    char content_directory[4]; // the drive's directory of packages
    unsigned int content_directory_length;
    WCHAR default_section[10]; // the section of the default language
    WCHAR line_end[3];
    WCHAR pad_be;
    WCHAR no_copy_line[11]; // marks a save made with XSAVEGAME_NOCOPY
    WCHAR pad_d6;
    WCHAR key_separator[2]; // between a key and its value
    WCHAR unicode_signature[2]; // UNICODE_SIGNATURE
} XapiMetaNames;

#endif
